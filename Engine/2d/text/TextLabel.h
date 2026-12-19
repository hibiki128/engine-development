#pragma once
#include <cstdint>
#include <d3d12.h>
#include <resource/FrameUploadBuffer.h>
#include <string>
#include <type/Vector2.h>
#include <type/Vector4.h>
#include <wrl.h>

namespace Hagine {

/// <summary>
/// 実行中に文字列を画面へ描く文字ラベル
/// </summary>
class TextLabel
{
  public:
    static constexpr const char *kDefaultFont = "NotoSansJP-Medium.ttf"; // 既定のフォント（fonts からの相対パス）

    TextLabel();

    /// <summary>
    /// 画像とバッファを GPU の使用後に解放
    /// </summary>
    ~TextLabel();

    TextLabel(const TextLabel &) = delete;
    TextLabel &operator=(const TextLabel &) = delete;

    /// <summary>
    /// 初期化
    /// </summary>
    /// <param name="text">文字列（UTF-8、\n で改行）</param>
    /// <param name="position">表示位置 [px]</param>
    /// <param name="fontSize">文字の大きさ [px]</param>
    void Initialize(const std::string &text, const Vector2 &position = {0.0f, 0.0f}, float fontSize = 32.0f);

    /// <summary>
    /// 描画（DrawSystem に登録した描画処理の中で1フレームに1回）
    /// </summary>
    void Draw();

    /// ===================================================
    /// Getter
    /// ===================================================
    const std::string &GetText() const { return text_; }
    const std::string &GetFont() const { return font_; }
    float GetFontSize() const { return fontSize_; }
    const Vector2 &GetPosition() const { return position_; }
    const Vector2 &GetAnchorPoint() const { return anchorPoint_; }
    const Vector4 &GetColor() const { return color_; }
    float GetOutlineThickness() const { return outlineThickness_; }
    const Vector4 &GetOutlineColor() const { return outlineColor_; }

    /// <summary>
    /// 文字の範囲の大きさ [px]（縁取りは含まない）
    /// </summary>
    Vector2 GetSize() const;

    /// ===================================================
    /// Setter
    /// ===================================================

    /// <summary>
    /// 文字列の変更（UTF-8、\n で改行）
    /// </summary>
    void SetText(const std::string &text);

    /// <summary>
    /// フォントの変更（fonts からの相対パス）
    /// </summary>
    void SetFont(const std::string &font);

    /// <summary>
    /// 文字の大きさの変更 [px]
    /// </summary>
    void SetFontSize(float fontSize);

    /// <summary>
    /// 文字の色の変更（アルファは画像を作り直さずに反映）
    /// </summary>
    void SetColor(const Vector4 &color);

    /// <summary>
    /// 不透明度の変更
    /// </summary>
    void SetAlpha(float alpha) { color_.w = alpha; }

    /// <summary>
    /// 縁取りの変更（太さ 0 で縁取りなし）
    /// </summary>
    /// <param name="thickness">太さ [px]</param>
    /// <param name="color">縁取りの色</param>
    void SetOutline(float thickness, const Vector4 &color = {0.0f, 0.0f, 0.0f, 1.0f});

    void SetPosition(const Vector2 &position) { position_ = position; }
    void SetAnchorPoint(const Vector2 &anchorPoint) { anchorPoint_ = anchorPoint; } // 0〜1（左上 0,0 / 中央 0.5,0.5）

  private:
    /// <summary>
    /// 頂点1つ（Bubble.VS.hlsl の入力と同じ並び）
    /// </summary>
    struct Vertex
    {
        Vector2 position; // 画面上の位置 [px]
        Vector2 texcoord; // 画像内の位置
        Vector4 color;    // 掛ける色
    };

    /// <summary>
    /// 文字の画像を作り直して GPU へ送信
    /// </summary>
    void Rebuild();

    /// <summary>
    /// 文字の画像と SRV を GPU の使用後に解放
    /// </summary>
    void ReleaseTexture();

    std::string text_;                                    // 文字列
    std::string font_ = kDefaultFont;                     // フォント
    float fontSize_ = 32.0f;                              // 文字の大きさ [px]
    Vector2 position_ = {0.0f, 0.0f};                     // 表示位置 [px]
    Vector2 anchorPoint_ = {0.0f, 0.0f};                  // 表示位置に合わせる点
    Vector4 color_ = {1.0f, 1.0f, 1.0f, 1.0f};            // 文字の色
    float outlineThickness_ = 0.0f;                       // 縁取りの太さ [px]
    Vector4 outlineColor_ = {0.0f, 0.0f, 0.0f, 1.0f};     // 縁取りの色
    bool dirty_ = true;                                   // 画像の作り直しが必要か
    mutable bool sizeDirty_ = true;                       // 大きさの測り直しが必要か
    mutable Vector2 size_ = {0.0f, 0.0f};                 // 文字の範囲の大きさ [px]

    Microsoft::WRL::ComPtr<ID3D12Resource> texture_;      // 文字の画像
    uint32_t srvIndex_ = 0;                               // 文字の画像の SRV
    Vector2 imageSize_ = {0.0f, 0.0f};                    // 文字の画像の大きさ [px]
    Vector2 textOffset_ = {0.0f, 0.0f};                   // 画像の左上から文字の範囲の左上まで [px]
    FrameUploadBuffer vertexBuffer_;                      // 頂点
    FrameUploadBuffer constantBuffer_;                    // 画面の大きさ
};

} // namespace Hagine
