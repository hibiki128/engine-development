#pragma once
#include <d3d12.h>
#include <string>
#include <type/Vector2.h>
#include <type/Vector4.h>
#include <vector>
#include <wrl.h>

namespace Hagine {
struct TextSpriteSource;

/// <summary>
/// 文字を PNG（images/Text/）に描いてスプライトとして登録するシングルトン
/// </summary>
class TextRenderer
{
  private:
    TextRenderer() = default;
    ~TextRenderer() = default;
    TextRenderer(const TextRenderer &) = delete;
    TextRenderer &operator=(const TextRenderer &) = delete;

  public:
    /// <summary>
    /// シングルトンインスタンスの取得
    /// </summary>
    static TextRenderer *GetInstance()
    {
        static TextRenderer instance;
        return &instance;
    }

    static const std::string kSaveFolderRelative; // 保存先（images ルートからの相対パス "Text"）
    static const std::string kSaveFolder;         // 保存先の実パス

    /// <summary>
    /// 文字の画像を作成してスプライトとして登録（同名スプライトは置き換え）
    /// </summary>
    /// <param name="spriteName">スプライト名（画像のファイル名にも使用）</param>
    /// <param name="text">描画する文章</param>
    /// <param name="fontKey">TextureManager::MakeFontKey() で作ったフォントキー</param>
    /// <param name="position">表示位置</param>
    /// <param name="color">文字色</param>
    /// <param name="outlineEnabled">縁取りを付けるか</param>
    /// <param name="outlineThickness">縁取りの太さ(px)</param>
    /// <param name="outlineColor">縁取りの色</param>
    void CreateTextSprite(
        const std::string &spriteName,
        const std::string &text,
        const std::string &fontKey,
        Vector2 position = {0.0f, 0.0f},
        Vector4 color = {1.0f, 1.0f, 1.0f, 1.0f},
        bool outlineEnabled = false,
        float outlineThickness = 2.0f,
        Vector4 outlineColor = {0.0f, 0.0f, 0.0f, 1.0f});

    /// <summary>
    /// 登録済みスプライトの文字の画像を作り直し（位置・色などはそのまま）
    /// </summary>
    /// <param name="spriteName">作り直すスプライト</param>
    /// <param name="source">文章・フォント・縁取り</param>
    /// <param name="keepScale">画像の大きさが変わっても今の拡大率を維持するか</param>
    /// <returns>bool: 作り直せたか</returns>
    bool RebakeTextSprite(const std::string &spriteName, const TextSpriteSource &source, bool keepScale = true);

    /// <summary>
    /// 文字を固定セルに1文字ずつ並べた画像を作成してスプライトとして登録（同名スプライトは置き換え）
    /// </summary>
    /// <param name="spriteName">スプライト名（画像のファイル名にも使用）</param>
    /// <param name="chars">並べる文字列（例: "ABCDEFG"）</param>
    /// <param name="fontKey">TextureManager::MakeFontKey() で作ったフォントキー</param>
    /// <param name="cellWidth">1文字のセル幅(px)</param>
    /// <param name="cellHeight">1文字のセル高さ(px)</param>
    /// <param name="position">表示位置</param>
    /// <param name="color">文字色</param>
    /// <param name="outlineEnabled">縁取りを付けるか</param>
    /// <param name="outlineThickness">縁取りの太さ(px)</param>
    /// <param name="outlineColor">縁取りの色</param>
    void CreateCharacterAtlasSprite(
        const std::string &spriteName,
        const std::string &chars,
        const std::string &fontKey,
        int cellWidth = 64,
        int cellHeight = 64,
        Vector2 position = {0.0f, 0.0f},
        Vector4 color = {1.0f, 1.0f, 1.0f, 1.0f},
        bool outlineEnabled = false,
        float outlineThickness = 2.0f,
        Vector4 outlineColor = {0.0f, 0.0f, 0.0f, 1.0f});

    /// <summary>
    /// テキストスプライト作成 UI を専用の窓で描画
    /// </summary>
    void UpdateImGui();

    /// <summary>
    /// テキストスプライト作成 UI の中身だけを描画（窓は呼び出し側で用意）
    /// </summary>
    void DrawImGuiContents();

  private:
    /// <summary>
    /// 文章の RGBA ピクセル列を作成（RGB は白、A がグリフの濃さ。フォントが無効なら空）
    /// </summary>
    std::vector<uint8_t> BuildTextRGBA(
        const std::string &text,
        const std::string &fontKey,
        bool outlineEnabled,
        float outlineThickness,
        Vector4 outlineColor,
        int &outWidth,
        int &outHeight);

    /// <summary>
    /// 1文字ずつ固定セルに並べたアトラスの RGBA ピクセル列を作成
    /// </summary>
    std::vector<uint8_t> BuildCharacterAtlasRGBA(
        const std::vector<uint32_t> &codepoints,
        const std::string &fontKey,
        int cellWidth,
        int cellHeight,
        bool outlineEnabled,
        float outlineThickness,
        Vector4 outlineColor,
        int &outWidth,
        int &outHeight);

    /// <summary>
    /// 作成 UI のプレビュー画像を表示（入力が変わったときだけ更新。mode 0: 文章 / 1: アトラス）
    /// </summary>
    void DrawPreview(int mode, const std::string &fontKey);

    /// <summary>
    /// 文章を PNG に保存して読み込み直し
    /// </summary>
    /// <returns>std::string: 読み込み用の相対パス（"Text/xxx.png"。失敗時は空）</returns>
    std::string RenderTextToFile(
        const std::string &spriteName,
        const std::string &text,
        const std::string &fontKey,
        bool outlineEnabled,
        float outlineThickness,
        Vector4 outlineColor);

    /// <summary>
    /// アトラスを PNG に保存して読み込み直し
    /// </summary>
    /// <returns>std::string: 読み込み用の相対パス（"Text/xxx.png"。失敗時は空）</returns>
    std::string RenderCharacterAtlasToFile(
        const std::string &spriteName,
        const std::vector<uint32_t> &codepoints,
        const std::string &fontKey,
        int cellWidth,
        int cellHeight,
        bool outlineEnabled,
        float outlineThickness,
        Vector4 outlineColor);

    /// <summary>
    /// RGBA ピクセル列を PNG として Text/ へ保存して読み込み直し
    /// </summary>
    /// <returns>std::string: 読み込み用の相対パス（失敗時は空）</returns>
    std::string SavePng(const std::string &spriteName, const std::vector<uint8_t> &pixels, int width, int height);

    /// <summary>
    /// 保存先フォルダが無ければ作成
    /// </summary>
    void EnsureOutputDirectory();

    int imguiMode_ = 0; // 作成モード（0: テキストスプライト, 1: アトラススプライト）

    // ---- テキストスプライトの入力 ----
    char imguiSpriteName_[128] = {};                         // スプライト名
    char imguiText_[256] = {};                               // 文章
    int imguiFontIndex_ = 0;                                 // 選択中のフォント
    int imguiFontSize_ = 0;                                  // 焼き直すフォントサイズ
    std::string imguiFontSizeSource_;                        // imguiFontSize_ を取ったフォントキー
    float imguiPosition_[2] = {0.0f, 0.0f};                  // 表示位置
    float imguiColor_[4] = {1.0f, 1.0f, 1.0f, 1.0f};         // 文字色
    bool imguiOutlineEnabled_ = false;                       // 縁取りを付けるか
    float imguiOutlineThickness_ = 2.0f;                     // 縁取りの太さ(px)
    float imguiOutlineColor_[4] = {0.0f, 0.0f, 0.0f, 1.0f};  // 縁取りの色

    // ---- プレビューのキャッシュ ----
    std::string textPreviewSig_;                          // テキストプレビューの入力シグネチャ
    D3D12_GPU_DESCRIPTOR_HANDLE textPreviewHandle_ = {};  // テキストプレビューのGPUハンドル
    int textPreviewWidth_ = 0;                            // テキストプレビュー画像の幅
    int textPreviewHeight_ = 0;                           // テキストプレビュー画像の高さ
    std::string atlasPreviewSig_;                         // アトラスプレビューの入力シグネチャ
    D3D12_GPU_DESCRIPTOR_HANDLE atlasPreviewHandle_ = {}; // アトラスプレビューのGPUハンドル
    int atlasPreviewWidth_ = 0;                           // アトラスプレビュー画像の幅
    int atlasPreviewHeight_ = 0;                          // アトラスプレビュー画像の高さ

    // ---- アトラススプライトの入力 ----
    char imguiAtlasSpriteName_[128] = {};                         // スプライト名
    char imguiAtlasChars_[256] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ";    // 並べる文字列
    int imguiAtlasFontIndex_ = 0;                                 // 選択中のフォント
    int imguiAtlasCellWidth_ = 64;                                // セル幅(px)
    int imguiAtlasCellHeight_ = 64;                               // セル高さ(px)
    float imguiAtlasPosition_[2] = {0.0f, 0.0f};                  // 表示位置
    float imguiAtlasColor_[4] = {1.0f, 1.0f, 1.0f, 1.0f};         // 文字色
    bool imguiAtlasOutlineEnabled_ = false;                       // 縁取りを付けるか
    float imguiAtlasOutlineThickness_ = 2.0f;                     // 縁取りの太さ(px)
    float imguiAtlasOutlineColor_[4] = {0.0f, 0.0f, 0.0f, 1.0f};  // 縁取りの色
};
} // namespace Hagine
