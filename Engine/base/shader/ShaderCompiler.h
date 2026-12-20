#pragma once
#include "Windows.h"
#include "d3d12.h"
// dxcapi.h は d3d12shader.h より先に include
#include "dxcapi.h"
#include "d3d12shader.h"
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>
#include <wrl.h>

namespace Hagine {

/// <summary>
/// DXC による HLSL のコンパイルとコンパイル結果の使い回し
/// </summary>
class ShaderCompiler
{
  public:
    ShaderCompiler() = default;
    ~ShaderCompiler() = default;
    ShaderCompiler(const ShaderCompiler &) = delete;
    ShaderCompiler &operator=(const ShaderCompiler &) = delete;

    /// <summary>
    /// 初期化（DXC コンパイラの生成）
    /// </summary>
    void Initialize();

    /// <summary>
    /// 終了処理（DXC 関連の解放）
    /// </summary>
    void Finalize();

    /// <summary>
    /// シェーダーをコンパイル
    /// </summary>
    /// <param name="filePath">コンパイルするシェーダーファイルのパス</param>
    /// <param name="profile">コンパイルに使用するプロファイル</param>
    /// <returns>コンパイル済みバイナリ（呼び出し側で Release）</returns>
    IDxcBlob *Compile(const std::wstring &filePath, const wchar_t *profile);

    /// <summary>
    /// シェーダーをコンパイルしてリフレクションを取得
    /// </summary>
    /// <param name="filePath">コンパイルするシェーダーファイルのパス</param>
    /// <param name="profile">コンパイルに使用するプロファイル</param>
    /// <param name="ppReflection">リフレクションの受け取り先（呼び出し側で Release）</param>
    /// <returns>コンパイル済みバイナリ（呼び出し側で Release）</returns>
    IDxcBlob *CompileWithReflection(const std::wstring &filePath, const wchar_t *profile,
                                    ID3D12ShaderReflection **ppReflection);

    /// <summary>
    /// コンパイルが通るかを確認（失敗時も停止しない）
    /// </summary>
    /// <param name="filePath">コンパイルするシェーダーファイルのパス</param>
    /// <param name="profile">コンパイルに使用するプロファイル</param>
    /// <param name="outError">失敗時の DXC のメッセージ（省略可）</param>
    /// <returns>bool: コンパイルが通れば true</returns>
    bool TryCompile(const std::wstring &filePath, const wchar_t *profile,
                    std::string *outError = nullptr);

    /// <summary>
    /// メモリ上の HLSL をコンパイル（失敗時も停止しない・結果の使い回しなし）
    /// </summary>
    /// <param name="source">HLSL のソース</param>
    /// <param name="virtualPath">ソースの置き場所とみなすパス（#include の検索基準）</param>
    /// <param name="profile">コンパイルに使用するプロファイル</param>
    /// <param name="ppReflection">リフレクションの受け取り先（不要なら nullptr）</param>
    /// <param name="outError">失敗時の DXC のメッセージ</param>
    /// <returns>IDxcBlob*: 失敗時は nullptr</returns>
    IDxcBlob *CompileSource(const std::string &source, const std::wstring &virtualPath, const wchar_t *profile,
                            ID3D12ShaderReflection **ppReflection, std::string &outError);

    /// <summary>
    /// メモリ上のコンパイル結果を全て破棄
    /// </summary>
    void ClearCache();

    /// <summary>
    /// コンパイル結果の使い回しの統計を取得
    /// </summary>
    /// <param name="outHits">使い回した回数</param>
    /// <param name="outMisses">コンパイルした回数</param>
    /// <param name="outEntries">保持しているコンパイル結果の数</param>
    void GetCacheStats(size_t &outHits, size_t &outMisses, size_t &outEntries) const;

    /// <summary>
    /// Getter
    /// </summary>
    IDxcUtils *GetDxcUtils() const { return pDxcUtils_; }
    IDxcCompiler3 *GetDxcCompiler() const { return pDxcCompiler_; }

  private:
    /// <summary>
    /// 1本分のコンパイル結果
    /// </summary>
    struct CachedShader
    {
        std::filesystem::file_time_type writeTime{};     // コンパイル時のファイルの更新時刻
        Microsoft::WRL::ComPtr<IDxcBlob> object;         // 実行用のバイナリ
        Microsoft::WRL::ComPtr<IDxcBlob> reflectionData; // リフレクションの元データ
    };

    /// <summary>
    /// 保持したデータからリフレクションを作成
    /// </summary>
    void CreateReflectionFromCache(const CachedShader &cached, ID3D12ShaderReflection **ppReflection);

    /// <summary>
    /// 前回の起動時のコンパイル結果をファイルから読み込み
    /// </summary>
    /// <param name="key">ファイル・プロファイル・最適化の指定をまとめたキー</param>
    /// <param name="outEntry">読み込み結果</param>
    /// <returns>使えるコンパイル結果があったか</returns>
    bool LoadFromDisk(const std::string &key, CachedShader &outEntry);

    /// <summary>
    /// コンパイル結果をファイルへ保存
    /// </summary>
    /// <param name="key">ファイル・プロファイル・最適化の指定をまとめたキー</param>
    /// <param name="dependencyPaths">コンパイルで参照したファイル（include を含む）</param>
    /// <param name="entry">コンパイル結果</param>
    void SaveToDisk(const std::string &key, const std::vector<std::string> &dependencyPaths, const CachedShader &entry);

    std::unordered_map<std::wstring, CachedShader> cache_; // パス + "|" + プロファイル → コンパイル結果
    size_t cacheHits_ = 0;                                 // 使い回した回数
    size_t cacheMisses_ = 0;                               // コンパイルした回数

    // DXC コンパイラ関連
    IDxcUtils *pDxcUtils_ = nullptr;
    IDxcCompiler3 *pDxcCompiler_ = nullptr;
    IDxcIncludeHandler *pIncludeHandler_ = nullptr; // include の読み込み
};
} // namespace Hagine
