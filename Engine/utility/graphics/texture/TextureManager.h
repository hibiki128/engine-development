#pragma once
#include <imgui/imstb_truetype.h>
#include "DirectXCommon.h"
#include "d3d12.h"
#include "DirectXTex/DirectXTex.h"
#include "string"
#include "unordered_map"
#include "wrl.h"
#include <unordered_set>
#include <graphics/srv/SrvManager.h>
#include <array>
#include <memory>
#include <vector>

namespace Hagine {

namespace TextureDiskCache {
class Compressor;
}

/// <summary>
/// テクスチャ・フォントアトラスの読み込みと SRV の管理
/// </summary>
class TextureManager
{
  private:
    TextureManager();
    ~TextureManager();
    TextureManager(TextureManager &) = delete;
    TextureManager &operator=(TextureManager &) = delete;

  public:
    /// <summary>
    /// フォントアトラス1つ分のデータ（ASCII 32〜127 の96文字）
    /// </summary>
    struct FontData
    {
        std::array<stbtt_bakedchar, 96> charData;        // 各グリフのUV・オフセット情報
        int atlasWidth;                                  // アトラスの幅
        int atlasHeight;                                 // アトラスの高さ
        uint32_t srvIndex;                               // SRVインデックス
        D3D12_CPU_DESCRIPTOR_HANDLE srvHandleCPU;        // SRVのCPUハンドル
        D3D12_GPU_DESCRIPTOR_HANDLE srvHandleGPU;        // SRVのGPUハンドル
        Microsoft::WRL::ComPtr<ID3D12Resource> resource; // アトラスのテクスチャ
        std::vector<uint8_t> atlasPixels;                // 文字画像の合成用のグレースケールアトラス
        std::shared_ptr<std::vector<uint8_t>> ttfBuffer; // TTFファイルの生データ
        float fontSize;                                  // フォントサイズ
    };

    /// <summary>
    /// まとめて読み込んだテクスチャの枚数
    /// </summary>
    struct BatchLoadResult
    {
        int loaded = 0;                  // 新しく読み込んだ枚数
        int shared = 0;                  // 読み込み済みのテクスチャと中身が同じで共有した枚数
        int failed = 0;                  // 読み込めなかった枚数
        int cached = 0;                  // 前回の展開結果を使用した枚数
        double readMilliseconds = 0.0;   // ファイルの読み込みにかかった時間
        double decodeMilliseconds = 0.0; // 展開とミップマップ作成にかかった時間
        double uploadMilliseconds = 0.0; // GPU リソースの作成と転送の記録にかかった時間
    };

    /// <summary>
    /// 初期化
    /// </summary>
    void Initialize(SrvManager *pSrvManager);

    /// <summary>
    /// シングルトンインスタンスの取得
    /// </summary>
    static TextureManager *GetInstance()
    {
        static TextureManager instance;
        return &instance;
    }

    /// <summary>
    /// 終了
    /// </summary>
    void Finalize();

    /// <summary>
    /// テクスチャファイルの読み込み
    /// </summary>
    /// <param name="filePath">images ルートからの相対パス</param>
    void LoadTexture(const std::string &filePath);

    /// <summary>
    /// 複数のテクスチャファイルを並列で展開してまとめて読み込み
    /// </summary>
    /// <param name="filePaths">images ルートからの相対パスの一覧</param>
    /// <returns>BatchLoadResult: 読み込んだ枚数</returns>
    BatchLoadResult LoadTextures(const std::vector<std::string> &filePaths);

    /// <summary>
    /// 差し替えで退避したリソースのうち GPU が使い終わった物を解放（毎フレーム1回）
    /// </summary>
    void EndFrame();

    /// <summary>
    /// 読み込み済みテクスチャの中身をファイルから読み直し（SRVインデックスは据え置き）
    /// </summary>
    /// <param name="filePath">images ルートからの相対パス</param>
    void ReloadTexture(const std::string &filePath);

    /// <summary>
    /// images ルート配下のテクスチャを全て読み込み
    /// </summary>
    void LoadAllTextures();

    /// <summary>
    /// フォントファイルからグリフアトラスを生成して SRV に登録
    /// </summary>
    /// <param name="fontFilePath">fonts ルートからの相対パス</param>
    /// <param name="fontSize">ベイクするフォントサイズ（ピクセル）</param>
    /// <param name="atlasWidth">アトラスの初期の幅（入りきらなければ倍に拡大）</param>
    /// <param name="atlasHeight">アトラスの初期の高さ（入りきらなければ倍に拡大）</param>
    void LoadFontTexture(const std::string &fontFilePath, float fontSize, int atlasWidth = 512, int atlasHeight = 512);

    /// <summary>
    /// 読み込み済みのフォントを別のサイズで読み込み直し
    /// </summary>
    /// <param name="fontFilePath">fonts ルートからの相対パス</param>
    /// <param name="fontSize">新しいサイズ（ピクセル）</param>
    void ReloadFontTexture(const std::string &fontFilePath, float fontSize);

    /// <summary>
    /// ファイルパスからSRVインデックスを取得
    /// </summary>
    uint32_t GetTextureIndexByFilePath(const std::string &filePath);

    /// <summary>
    /// ファイルパスからGPUデスクリプタハンドルを取得
    /// </summary>
    D3D12_GPU_DESCRIPTOR_HANDLE GetSrvHandleGPU(const std::string &filePath);

    /// <summary>
    /// RGBA のピクセル列から動的テクスチャを生成・更新（キーごとに SRV インデックスを固定）
    /// </summary>
    /// <param name="key">動的テクスチャの識別キー</param>
    /// <param name="rgba">幅×高さ×4バイトのRGBAピクセル列</param>
    /// <param name="width">画像の幅（px）</param>
    /// <param name="height">画像の高さ（px）</param>
    /// <returns>D3D12_GPU_DESCRIPTOR_HANDLE: SRVのGPUハンドル</returns>
    D3D12_GPU_DESCRIPTOR_HANDLE UpdateDynamicTexture(const std::string &key, const uint8_t *rgba, int width, int height);

    /// <summary>
    /// ファイルパスからテクスチャのメタデータを取得
    /// </summary>
    const DirectX::TexMetadata &GetMetaData(const std::string &filePath);

    /// <summary>
    /// ファイルパスからテクスチャリソースを取得（別のテーブルへ SRV を作り直す用）
    /// </summary>
    /// <param name="filePath">ファイルパス</param>
    /// <returns>ID3D12Resource*: 読み込まれていなければ nullptr</returns>
    ID3D12Resource *GetTextureResource(const std::string &filePath);

    /// <summary>
    /// フォントキーからフォントアトラスデータを取得（無ければ nullptr）
    /// </summary>
    const FontData *GetFontData(const std::string &fontKey) const;

    /// <summary>
    /// フォントパスとサイズからフォントキーを生成
    /// </summary>
    static std::string MakeFontKey(const std::string &fontFilePath, float fontSize);

    /// <summary>
    /// フォントのファイル名だけで読み込み済みフォントのキーを検索
    /// </summary>
    /// <param name="fontFilePath">fonts ルートからの相対パス</param>
    /// <returns>std::string: 見つかったキー（無ければ空文字）</returns>
    std::string FindFontKey(const std::string &fontFilePath) const;

    /// <summary>
    /// 読み込み済みフォントのキー一覧を取得
    /// </summary>
    std::vector<std::string> GetAllFontKeys() const;

    /// <summary>
    /// 描画テクスチャのテクスチャ名の頭（"RenderTexture/名前" で描画テクスチャを指定）
    /// </summary>
    static constexpr const char *kRenderTexturePrefix = "RenderTexture/";

    /// <summary>
    /// 描画テクスチャを指すテクスチャ名か
    /// </summary>
    /// <param name="filePath">テクスチャ名</param>
    static bool IsRenderTexturePath(const std::string &filePath);

    /// <summary>
    /// 描画テクスチャの名前へ中身を設定（SRV 番号は名前ごとに固定）
    /// </summary>
    /// <param name="filePath">"RenderTexture/名前"</param>
    /// <param name="pResource">描画結果のリソース</param>
    /// <param name="width">幅</param>
    /// <param name="height">高さ</param>
    void BindRenderTexture(const std::string &filePath, ID3D12Resource *pResource, uint32_t width, uint32_t height);

    /// <summary>
    /// 描画テクスチャの名前を代わりのテクスチャへ戻す
    /// </summary>
    /// <param name="filePath">"RenderTexture/名前"</param>
    void UnbindRenderTexture(const std::string &filePath);

    /// <summary>
    /// Getter
    /// </summary>
    bool GetDDS() { return isDDS_; }
    SrvManager *GetSrvManager() { return pSrvManager_; }

  private:
    /// <summary>
    /// テクスチャ1枚分のデータ
    /// </summary>
    struct TextureData
    {
        DirectX::TexMetadata metadata;                   // 画像の幅や高さなどの情報
        Microsoft::WRL::ComPtr<ID3D12Resource> resource; // テクスチャリソース（中身が同じテクスチャと共有）
        uint32_t srvIndex;                               // SRVインデックス
        D3D12_CPU_DESCRIPTOR_HANDLE srvHandleCPU;        // SRV作成時に必要なCPUハンドル
        D3D12_GPU_DESCRIPTOR_HANDLE srvHandleGPU;        // 描画コマンドに必要なGPUハンドル
    };

    /// <summary>
    /// 読み込み中の画像1枚分のデータ
    /// </summary>
    struct ImageJob
    {
        std::string filePath;          // images ルートからの相対パス
        std::string fullPath;          // 実パス（textureDatas_ のキー）
        std::vector<uint8_t> bytes;    // ファイルの中身
        uint64_t contentHash = 0;      // ファイルの中身のハッシュ
        DirectX::ScratchImage image;   // ミップマップ込みの展開済みの画像
        bool isDDS = false;            // DDS ファイルか
        bool read = false;             // ファイルを読み込めたか
        bool decoded = false;          // 画像を展開できたか
        bool fromCache = false;        // 前回の展開結果を使用したか
        bool needsCompression = false; // BC7 圧縮の依頼が必要か
        int sameContentAs = -1;        // 同じ一覧内で中身が同じ先の件の番号（無ければ -1）
        std::string failReason;        // 読み込めなかった理由
    };

    /// <summary>
    /// 画像ファイルの中身を読み込んでハッシュを算出（別スレッドから呼び出し可能）
    /// </summary>
    static void ReadImageFile(ImageJob &job);

    /// <summary>
    /// 読み込んだ中身を展開してミップマップを作成（別スレッドから呼び出し可能）
    /// </summary>
    static void DecodeImage(ImageJob &job);

    /// <summary>
    /// 展開した画像を GPU へ転送して SRV を登録（メインスレッド専用）
    /// </summary>
    /// <param name="job">読み込み中の画像</param>
    /// <param name="result">枚数の集計先</param>
    void RegisterImage(ImageJob &job, BatchLoadResult &result);

    /// <summary>
    /// BC7 圧縮が必要な画像を圧縮スレッドへ依頼（ファイルの中身を移動）
    /// </summary>
    void QueueCompression(ImageJob &job);

    /// <summary>
    /// 中身が同じ読み込み済みのテクスチャを検索
    /// </summary>
    /// <param name="contentHash">ファイルの中身のハッシュ</param>
    /// <returns>const TextureData*: 無ければ nullptr</returns>
    const TextureData *FindSameContent(uint64_t contentHash) const;

    /// <summary>
    /// 実パスからテクスチャを検索（無ければ代わりのテクスチャ）
    /// </summary>
    /// <param name="fullPath">実パス（textureDatas_ のキー）</param>
    const TextureData &FindOrFallback(const std::string &fullPath);

    /// <summary>
    /// 描画テクスチャの名前の置き場所を用意（無ければ代わりのテクスチャを設定して作成）
    /// </summary>
    /// <param name="fullPath">実パス（textureDatas_ のキー）</param>
    TextureData &EnsureRenderTextureSlot(const std::string &fullPath);

    /// <summary>
    /// 置き場所へ代わりのテクスチャを設定
    /// </summary>
    /// <param name="data">設定先</param>
    void WriteFallbackSrv(TextureData &data);

    /// <summary>
    /// 差し替えた旧リソースを GPU が使い終わるまで退避
    /// </summary>
    void RetireResources(TextureData &data);

    /// <summary>
    /// 差し替えで退避したリソースと退避したフレーム番号
    /// </summary>
    struct RetiredResource
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> resource; // 退避したリソース
        uint64_t frame = 0;                              // 退避したフレーム番号
    };

    static constexpr const char *kFallbackTexture = "debug/white1x1.png"; // 代わりのテクスチャ（images ルートからの相対パス）
    static constexpr uint64_t kRetireFrames = 4;                          // 退避したリソースを解放するまでのフレーム数
    static constexpr size_t kDecodeChunkSize = 32;                        // 一度に展開して保持する画像の数

    std::unordered_map<std::string, TextureData> textureDatas_;    // 実パス → テクスチャデータ
    std::unordered_set<std::string> missingTextures_;              // 読み込めなかった画像の実パス（ReloadTexture で解除）
    std::unordered_map<uint64_t, std::string> contentOwners_;      // 中身のハッシュ → 同じ中身を読み込み済みの実パス
    std::unordered_map<std::string, TextureData> dynamicTextures_; // キー → 動的テクスチャ
    std::vector<RetiredResource> retiredResources_;                // GPU が使い終わるのを待つ旧リソース
    std::unordered_map<std::string, FontData> fontDatas_;          // フォントキー → フォントデータ
    uint64_t frameCounter_ = 0;                                    // EndFrame で進むフレーム番号
    std::unique_ptr<TextureDiskCache::Compressor> compressor_;         // 別スレッドの BC7 圧縮

    DirectXCommon *pDxCommon_ = nullptr;
    SrvManager *pSrvManager_ = nullptr;

    bool isDDS_ = false; // 最後に読み込んだ画像が DDS か
};
} // namespace Hagine
