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

namespace Hagine {
class TextureManager
{
  private:
    TextureManager() = default;
    ~TextureManager() = default;
    TextureManager(TextureManager &) = delete;
    TextureManager &operator=(TextureManager &) = delete;

    // -----------------------------------------------------------------------
    // 公開型定義
    // GetFontData() の戻り値として呼び出し側が参照するため public に定義する
    // C++ では非末尾の戻り値型はクラス外スコープで解決されるため、
    // メソッド宣言より前に定義しておく必要がある
    // -----------------------------------------------------------------------
  public:
    // フォントアトラス1つ分のデータ
    // ASCII 32('space') 〜 127 の96文字をベイク対象とする
    struct FontData
    {
        std::array<stbtt_bakedchar, 96> charData; // 各グリフのUV・オフセット情報
        int atlasWidth;
        int atlasHeight;
        uint32_t srvIndex;
        D3D12_CPU_DESCRIPTOR_HANDLE srvHandleCPU;
        D3D12_GPU_DESCRIPTOR_HANDLE srvHandleGPU;
        Microsoft::WRL::ComPtr<ID3D12Resource> resource;
        Microsoft::WRL::ComPtr<ID3D12Resource> intermediateResource;
        // CPU側でテキストテクスチャを合成するために保持するグレースケールアトラス
        std::vector<uint8_t> atlasPixels;
        std::shared_ptr<std::vector<uint8_t>> ttfBuffer; // TTFファイルの生データ
        float fontSize;                                  // フォントサイズ
    };

    // -----------------------------------------------------------------------
    // 公開メソッド
    // -----------------------------------------------------------------------
  public:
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
    void LoadTexture(const std::string &filePath);

    /// <summary>
    /// フレームの区切りを知らせる。差し替えで退避したリソースのうち、
    /// GPUが使い終わったものをここで解放する。毎フレーム1回呼ぶこと
    /// </summary>
    void EndFrame();

    /// <summary>
    /// 読み込み済みテクスチャの中身をファイルから読み直す。
    /// SRVインデックスは据え置きなので、既にこのテクスチャを参照しているスプライトは
    /// そのまま新しい絵に切り替わる。未ロードのパスなら LoadTexture と同じ動きをする。
    ///
    /// LoadAllTextures() が起動時に images 配下を丸ごと読み込むため、
    /// 実行中にPNGを書き換えても LoadTexture では中身が更新されない。
    /// テキストのPNGを作り直した直後など、ファイルを書き換えたときはこちらを呼ぶこと。
    /// </summary>
    /// <param name="filePath">images ルートからの相対パス</param>
    void ReloadTexture(const std::string &filePath);

    /// <summary>
    /// images ルート配下のテクスチャを再帰的に全て読み込む
    /// </summary>
    void LoadAllTextures();

    /// <summary>
    /// TTFフォントファイルからグリフアトラステクスチャを生成してSRVに登録する
    /// fontFilePath : fonts ルートからの相対パス
    /// fontSize     : ベイクするフォントサイズ（ピクセル単位）
    /// atlasWidth   : アトラステクスチャの幅（2のべき乗推奨）
    /// atlasHeight  : アトラステクスチャの高さ（2のべき乗推奨）
    /// </summary>
    void LoadFontTexture(const std::string &fontFilePath, float fontSize, int atlasWidth = 512, int atlasHeight = 512);

    /// <summary>
    /// 読み込み済みのフォントを、別のサイズで読み込み直す。
    ///
    /// 生成される文字画像の解像度はここで決めたサイズになるので、
    /// 調整UIから触って見た目を確かめたいとき用。
    /// 同じフォントの古いぶんは解放してから焼き直す
    /// </summary>
    /// <param name="fontFilePath">フォントのファイル名（fonts ルートからの相対）</param>
    /// <param name="fontSize">新しいサイズ（ピクセル）</param>
    void ReloadFontTexture(const std::string &fontFilePath, float fontSize);

    /// <summary>
    /// ファイルパスとフォントサイズからSRVインデックスを取得する
    /// </summary>
    uint32_t GetTextureIndexByFilePath(const std::string &filePath);

    /// <summary>
    /// ファイルパスからGPUデスクリプタハンドルを取得する
    /// </summary>
    D3D12_GPU_DESCRIPTOR_HANDLE GetSrvHandleGPU(const std::string &filePath);

    /// <summary>
    /// メモリ上のRGBA(8bit×4)ピクセル列から動的テクスチャを生成／更新する。
    /// key ごとにSRVインデックスを固定で確保し、以降は同じインデックスへ描画し直す。
    /// テキストプレビューのように毎フレーム内容が変わる用途向け。
    /// 返り値はImGui等で使えるGPUデスクリプタハンドル。
    /// </summary>
    /// <param name="key">動的テクスチャの識別キー（"__text_preview__" 等）</param>
    /// <param name="rgba">幅×高さ×4バイトのRGBAピクセル列（先頭行から順に）</param>
    /// <param name="width">画像の幅（px）</param>
    /// <param name="height">画像の高さ（px）</param>
    D3D12_GPU_DESCRIPTOR_HANDLE UpdateDynamicTexture(const std::string &key, const uint8_t *rgba, int width, int height);

    /// <summary>
    /// ファイルパスからテクスチャのメタデータを取得する
    /// </summary>
    const DirectX::TexMetadata &GetMetaData(const std::string &filePath);

    /// <summary>
    /// ファイルパスからテクスチャリソースそのものを取得する。
    /// シェーダー可視ヒープのデスクリプタはコピーできないので、
    /// 別のテーブルへ差したい側がSRVを作り直すために使う
    /// </summary>
    /// <param name="filePath">ファイルパス</param>
    /// <returns>ID3D12Resource*: 読み込まれていなければ nullptr</returns>
    ID3D12Resource *GetTextureResource(const std::string &filePath);

    /// <summary>
    /// フォントキーからフォントアトラスデータを取得する
    /// フォントキーは MakeFontKey() で生成したものを使用すること
    /// 見つからない場合は nullptr を返す
    /// </summary>
    const FontData *GetFontData(const std::string &fontKey) const;

    /// <summary>
    /// フォントキーを生成する（マップ検索用）
    /// fontFilePath と fontSize の組み合わせで一意なキーを作る
    /// </summary>
    static std::string MakeFontKey(const std::string &fontFilePath, float fontSize);

    /// <summary>
    /// 読み込み済みフォントのキーを、ファイル名だけで引く。
    ///
    /// キーは「ファイル名＋サイズ」なので、使う側がサイズを覚えていないと引けない。
    /// つまり LoadFontTexture に渡す数字と、使う側が持っている数字の2箇所を
    /// 常に一致させる必要があり、片方だけ変えると無言で引けなくなる。
    /// これを使えばサイズを書く場所が LoadFontTexture の1箇所で済む
    /// </summary>
    /// <param name="fontFilePath">フォントのファイル名（fonts ルートからの相対）</param>
    /// <returns>std::string: 見つかったキー。読み込まれていなければ空文字</returns>
    std::string FindFontKey(const std::string &fontFilePath) const;

    /// <summary>
    /// ロード済みフォントのキー一覧を返す（TextRendererのUI用）
    /// </summary>
    std::vector<std::string> GetAllFontKeys() const;

    /// <summary>
    /// 描画テクスチャのテクスチャ名の頭（"RenderTexture/名前" で描画テクスチャを指す）
    /// </summary>
    static constexpr const char *kRenderTexturePrefix = "RenderTexture/";

    /// <summary>
    /// 描画テクスチャを指すテクスチャ名か
    /// </summary>
    /// <param name="filePath">テクスチャ名</param>
    static bool IsRenderTexturePath(const std::string &filePath);

    /// <summary>
    /// 描画テクスチャの名前へ中身を差す（SRV 番号は名前ごとに固定）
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

    bool GetDDS() { return isDDS_; }

    SrvManager *GetSrvManager() { return pSrvManager_; }

    // -----------------------------------------------------------------------
    // 非公開型・メンバ
    // -----------------------------------------------------------------------
  private:
    // テクスチャ1枚分のデータ
    struct TextureData
    {
        DirectX::TexMetadata metadata;                   // 画像の幅や高さなどの情報
        Microsoft::WRL::ComPtr<ID3D12Resource> resource; // テクスチャリソース
        Microsoft::WRL::ComPtr<ID3D12Resource> intermediateResource;
        uint32_t srvIndex;
        D3D12_CPU_DESCRIPTOR_HANDLE srvHandleCPU; // SRV作成時に必要なCPUハンドル
        D3D12_GPU_DESCRIPTOR_HANDLE srvHandleGPU; // 描画コマンドに必要なGPUハンドル
    };

    /// <summary>
    /// 画像ファイルを読み、必要ならミップマップまで作って返す。
    /// 読めなければ AssetReport で知らせて false を返す（止めない）
    /// </summary>
    /// <param name="relPath">images ルートからの相対パス</param>
    /// <param name="outImage">読み込んだ画像（出力）</param>
    /// <returns>bool: 読み込めたら true</returns>
    bool LoadImageFile(const std::string &relPath, DirectX::ScratchImage &outImage);

    /// <summary>
    /// 実パスからテクスチャを引く。無ければ代わりのテクスチャ（kFallbackTexture）を返す。
    /// 見つからなかった画像を描こうとしても止めずに、白で描いて続けるため
    /// </summary>
    /// <param name="fullPath">実パス（＝textureDatas_ のキー）</param>
    const TextureData &FindOrFallback(const std::string &fullPath);

    /// <summary>
    /// 描画テクスチャの名前の置き場所を用意する（無ければ代わりのテクスチャを差して作る）
    /// </summary>
    /// <param name="fullPath">実パス（＝textureDatas_ のキー）</param>
    TextureData &EnsureRenderTextureSlot(const std::string &fullPath);

    /// <summary>
    /// 置き場所へ代わりのテクスチャを差す
    /// </summary>
    /// <param name="data">差し先</param>
    void WriteFallbackSrv(TextureData &data);

    // 見つからない・読めないときに代わりに使うテクスチャ（images ルートからの相対パス）
    static constexpr const char *kFallbackTexture = "debug/white1x1.png";

    // ファイルパスをキーとするテクスチャデータのマップ
    std::unordered_map<std::string, TextureData> textureDatas_;

    // 読めなかった画像の実パス。描画のたびに読み直そうとしないように覚えておく（ReloadTexture で外す）
    std::unordered_set<std::string> missingTextures_;

    // 動的テクスチャ（メモリから毎回書き換える用途）。キーで固定SRVインデックスを保持する。
    std::unordered_map<std::string, TextureData> dynamicTextures_;
    /// <summary>
    /// 差し替えで捨てたリソースと、それを捨てたフレーム番号
    /// </summary>
    struct RetiredResource
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> resource; // 捨てたリソース
        uint64_t frame = 0;                              // 捨てたときのフレーム番号
    };

    // テクスチャ差し替え時の旧リソース。GPUが使い終わるまで解放しない
    std::vector<RetiredResource> retiredResources_;

    // EndFrame() で進むフレーム番号
    uint64_t frameCounter_ = 0;

    // 退避したリソースを解放するまでに待つフレーム数。
    // コマンドリストは記録した次のフレームで実行されるので、
    // フレームバッファ数（2）より余裕を持たせておく
    static constexpr uint64_t kRetireFrames = 4;

    /// <summary>
    /// 差し替えた旧リソースを退避させる（GPUが使い終わるまで持っておく）
    /// </summary>
    void RetireResources(TextureData &data);

    // MakeFontKey() で生成したキーをキーとするフォントデータのマップ
    std::unordered_map<std::string, FontData> fontDatas_;

    DirectXCommon *pDxCommon_ = nullptr;
    SrvManager *pSrvManager_ = nullptr;

    bool isDDS_ = false;

    // SRVインデックスのオフセット（=1）。エンジン共通の +1 規約（.cpp 参照）。
    static uint32_t kSRVIndexTop;
};
} // namespace Hagine
