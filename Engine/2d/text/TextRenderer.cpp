#define NOMINMAX
#include "TextRenderer.h"
#include "debug/log/Logger.h"
#include "../SpriteCommon.h"
#include "../SpriteManager.h"
#include <asset/AssetPath.h>
#include <graphics/texture/TextureManager.h>
#include <string/StringUtility.h>
#include <DirectXTex/DirectXTex.h>
#include <imgui/imstb_truetype.h>
#ifdef USE_IMGUI
#include <imgui.h>
#endif // USE_IMGUI
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <vector>
#include <wincodec.h>

namespace Hagine {
const std::string TextRenderer::kSaveFolderRelative = "Text";
// LoadTexture と同じルートへ保存するため AssetPath で解決
const std::string TextRenderer::kSaveFolder = AssetPath::Image(TextRenderer::kSaveFolderRelative);

// --------------------------------------------------------------------------
// ローカルヘルパー
// --------------------------------------------------------------------------

/// <summary>
/// コードポイントを UTF-8 文字列に変換（BMP 外の文字にも対応）
/// </summary>
static std::string CodepointToUtf8(uint32_t codepoint)
{
    wchar_t wBuf[3] = {};
    int wLen = 0;
    if (codepoint < 0x10000)
    {
        wBuf[0] = static_cast<wchar_t>(codepoint);
        wLen = 1;
    }
    else
    {
        // BMP 外の文字はサロゲートペアに変換
        const uint32_t cp = codepoint - 0x10000;
        wBuf[0] = static_cast<wchar_t>(0xD800 + (cp >> 10));
        wBuf[1] = static_cast<wchar_t>(0xDC00 + (cp & 0x3FF));
        wLen = 2;
    }
    char buf[8] = {};
    WideCharToMultiByte(CP_UTF8, 0, wBuf, wLen, buf, sizeof(buf), nullptr, nullptr);
    return std::string(buf);
}

/// <summary>
/// UTF-8 文字列をコードポイントの配列に変換（サロゲートペアにも対応）
/// </summary>
static std::vector<uint32_t> Utf8ToCodepoints(const std::string &utf8)
{
    const std::wstring wide = StringUtility::ConvertString(utf8);
    std::vector<uint32_t> codepoints;
    for (size_t i = 0; i < wide.length(); ++i)
    {
        uint32_t cp = static_cast<uint32_t>(wide[i]);
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < wide.length())
        {
            const uint32_t low = static_cast<uint32_t>(wide[i + 1]);
            if (low >= 0xDC00 && low <= 0xDFFF)
            {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                ++i;
            }
        }
        codepoints.push_back(cp);
    }
    return codepoints;
}

/// <summary>
/// フォントキー（"ファイル名_サイズ"）からファイル名を取得
/// </summary>
static std::string FontFileOf(const std::string &fontKey)
{
    const size_t separator = fontKey.rfind('_');
    return separator == std::string::npos ? fontKey : fontKey.substr(0, separator);
}

// --------------------------------------------------------------------------
// 公開メソッド
// --------------------------------------------------------------------------

void TextRenderer::CreateTextSprite(
    const std::string &spriteName,
    const std::string &text,
    const std::string &fontKey,
    Vector2 position,
    Vector4 color,
    bool outlineEnabled,
    float outlineThickness,
    Vector4 outlineColor)
{
    const std::string relPath = RenderTextToFile(spriteName, text, fontKey, outlineEnabled, outlineThickness, outlineColor);
    if (relPath.empty())
    {
        return;
    }

    // 同名スプライトは置き換え
    SpriteManager *spriteManager = SpriteManager::GetInstance();
    if (spriteManager->GetSprite(spriteName) != nullptr)
    {
        spriteManager->UnregisterSprite(spriteName);
    }
    SpriteTransform transform;
    transform.position = position;
    transform.color = color;
    spriteManager->RegisterSprite(spriteName, relPath, transform);

    // 作り直し用に作成設定を記録
    if (SpriteData *sprite = spriteManager->GetSprite(spriteName))
    {
        sprite->textSource.text = text;
        sprite->textSource.font = FontFileOf(fontKey);
        sprite->textSource.outlineEnabled = outlineEnabled;
        sprite->textSource.outlineThickness = outlineThickness;
        sprite->textSource.outlineColor = outlineColor;
    }
}

bool TextRenderer::RebakeTextSprite(const std::string &spriteName, const TextSpriteSource &source, bool keepScale)
{
    SpriteData *sprite = SpriteManager::GetInstance()->GetSprite(spriteName);
    TextureManager *textureManager = TextureManager::GetInstance();
    const std::string fontKey = textureManager->FindFontKey(source.font);
    if (!sprite || !sprite->sprite || source.text.empty() || fontKey.empty())
    {
        return false;
    }

    // 拡大率の維持用に作り直す前の画像の大きさを保持
    const DirectX::TexMetadata &oldMetadata = textureManager->GetMetaData(sprite->textureFilePath);
    const Vector2 oldTexture = {static_cast<float>(oldMetadata.width), static_cast<float>(oldMetadata.height)};
    const Vector2 oldSize = sprite->sprite->GetSize();

    const std::string relPath = RenderTextToFile(spriteName, source.text, fontKey, source.outlineEnabled,
                                                 source.outlineThickness, source.outlineColor);
    if (relPath.empty())
    {
        return false;
    }
    sprite->textureFilePath = relPath;
    sprite->sprite->SetTexturePath(relPath);
    sprite->textSource = source;

    if (keepScale && oldTexture.x > 0.0f && oldTexture.y > 0.0f)
    {
        const Vector2 newTexture = sprite->sprite->GetSize();
        sprite->sprite->SetSize({oldSize.x * newTexture.x / oldTexture.x, oldSize.y * newTexture.y / oldTexture.y});
    }
    return true;
}

void TextRenderer::CreateCharacterAtlasSprite(
    const std::string &spriteName,
    const std::string &chars,
    const std::string &fontKey,
    int cellWidth,
    int cellHeight,
    Vector2 position,
    Vector4 color,
    bool outlineEnabled,
    float outlineThickness,
    Vector4 outlineColor)
{
    const std::vector<uint32_t> codepoints = Utf8ToCodepoints(chars);
    if (codepoints.empty())
    {
        return;
    }

    const std::string relPath = RenderCharacterAtlasToFile(
        spriteName, codepoints, fontKey,
        cellWidth, cellHeight,
        outlineEnabled, outlineThickness, outlineColor);
    if (relPath.empty())
    {
        return;
    }

    // 同名スプライトは置き換え
    SpriteManager *spriteManager = SpriteManager::GetInstance();
    if (spriteManager->GetSprite(spriteName) != nullptr)
    {
        spriteManager->UnregisterSprite(spriteName);
    }
    SpriteTransform transform;
    transform.position = position;
    transform.color = color;
    spriteManager->RegisterSprite(spriteName, relPath, transform);
}

void TextRenderer::UpdateImGui()
{
#ifdef USE_IMGUI
    if (ImGui::Begin("テキストレンダラー (TextRenderer)", nullptr, ImGuiWindowFlags_NoFocusOnAppearing))
    {
        DrawImGuiContents();
    }
    ImGui::End();
#endif // USE_IMGUI
}

void TextRenderer::DrawImGuiContents()
{
#ifdef USE_IMGUI
    // 作成モードの切り替え
    ImGui::PushStyleColor(ImGuiCol_CheckMark, ImVec4(0.45f, 0.68f, 0.52f, 1.0f));
    ImGui::RadioButton("テキストスプライト", &imguiMode_, 0);
    ImGui::SameLine();
    ImGui::RadioButton("アトラススプライト", &imguiMode_, 1);
    ImGui::PopStyleColor();
    ImGui::Separator();

    std::vector<std::string> fontKeys = TextureManager::GetInstance()->GetAllFontKeys();

    // ================================================================
    // テキストスプライト作成
    // ================================================================
    if (imguiMode_ == 0)
    {
        ImGui::SeparatorText("テキストスプライト作成");

        ImGui::InputText("スプライト名", imguiSpriteName_, sizeof(imguiSpriteName_));
        ImGui::InputText("テキスト", imguiText_, sizeof(imguiText_));

        if (!fontKeys.empty())
        {
            imguiFontIndex_ = std::clamp(imguiFontIndex_, 0, static_cast<int>(fontKeys.size()) - 1);
            const char *current = fontKeys[imguiFontIndex_].c_str();
            if (ImGui::BeginCombo("フォント", current))
            {
                for (int i = 0; i < static_cast<int>(fontKeys.size()); ++i)
                {
                    const bool selected = (i == imguiFontIndex_);
                    if (ImGui::Selectable(fontKeys[i].c_str(), selected))
                    {
                        imguiFontIndex_ = i;
                    }
                    if (selected)
                    {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }
        }
        else
        {
            ImGui::TextDisabled("フォントがありません。TextureManager::LoadFontTexture()を呼んでください。");
        }

        // フォントの解像度（焼いたサイズが文字画像の高さ）
        if (!fontKeys.empty())
        {
            ImGui::SeparatorText("フォントの解像度");

            const std::string &selectedKey = fontKeys[imguiFontIndex_];
            const TextureManager::FontData *selectedFont =
                TextureManager::GetInstance()->GetFontData(selectedKey);
            const int currentSize = selectedFont ? static_cast<int>(selectedFont->fontSize) : 0;

            // フォントが変わったら入力欄を今のサイズに合わせる
            if (imguiFontSizeSource_ != selectedKey)
            {
                imguiFontSizeSource_ = selectedKey;
                imguiFontSize_ = currentSize;
            }

            ImGui::Text("いまのサイズ: %d px", currentSize);
            ImGui::DragInt("焼き直すサイズ", &imguiFontSize_, 1.0f, 8, 512, "%d px");
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("生成される文字画像の高さ（ピクセル）。アトラスは自動で広がるので、フォントごとに上限を調べる必要はありません");
            }

            if (ImGui::Button("このサイズで焼き直す"))
            {
                // キーは "<ファイル名>_<サイズ>"（最後の '_' より前がファイル名）
                const size_t separator = selectedKey.rfind('_');
                if (separator != std::string::npos)
                {
                    TextureManager::GetInstance()->ReloadFontTexture(
                        selectedKey.substr(0, separator), static_cast<float>(imguiFontSize_));
                    imguiFontSizeSource_.clear(); // キーが変わるため次のフレームで取り直し
                }
            }
            ImGui::SameLine();
            ImGui::TextDisabled("(?)");
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("焼き直すと、これ以降に作る文字画像がこの解像度になります。既に Assets/images/Text にある画像は作り直されないので、全部そろえたいときはフォルダを空にしてから起動し直してください");
            }
        }

        ImGui::DragFloat2("座標", imguiPosition_, 1.0f);
        ImGui::ColorEdit4("文字色", imguiColor_);

        // アウトライン設定
        ImGui::SeparatorText("アウトライン設定");
        ImGui::Checkbox("アウトラインを有効にする", &imguiOutlineEnabled_);

        if (imguiOutlineEnabled_)
        {
            ImGui::DragFloat("太さ (px)", &imguiOutlineThickness_, 0.5f, 0.5f, 20.0f, "%.1f");
            ImGui::ColorEdit4("アウトライン色", imguiOutlineColor_);
        }
        else
        {
            ImGui::BeginDisabled();
            ImGui::DragFloat("太さ (px)", &imguiOutlineThickness_, 0.5f, 0.5f, 20.0f, "%.1f");
            ImGui::ColorEdit4("アウトライン色", imguiOutlineColor_);
            ImGui::EndDisabled();
        }

        // プレビュー
        DrawPreview(0, fontKeys.empty() ? std::string() : fontKeys[imguiFontIndex_]);

        ImGui::Separator();

        const bool canCreate = (imguiSpriteName_[0] != '\0') &&
                               (imguiText_[0] != '\0') &&
                               !fontKeys.empty();

        if (!canCreate)
        {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button("テキストスプライトを作成"))
        {
            CreateTextSprite(
                std::string(imguiSpriteName_),
                std::string(imguiText_),
                fontKeys[imguiFontIndex_],
                {imguiPosition_[0], imguiPosition_[1]},
                {imguiColor_[0], imguiColor_[1], imguiColor_[2], imguiColor_[3]},
                imguiOutlineEnabled_,
                imguiOutlineThickness_,
                {imguiOutlineColor_[0], imguiOutlineColor_[1], imguiOutlineColor_[2], imguiOutlineColor_[3]});
        }
        if (!canCreate)
        {
            ImGui::EndDisabled();
        }
    }

    // ================================================================
    // アトラススプライト作成（UV で1文字ずつ切り出して使用）
    // ================================================================
    if (imguiMode_ == 1)
    {
        ImGui::SeparatorText("アトラススプライト作成");
        ImGui::TextDisabled("全文字を1枚のテクスチャに配置します。UV操作で各文字を切り出して使用してください。");

        ImGui::InputText("スプライト名", imguiAtlasSpriteName_, sizeof(imguiAtlasSpriteName_));
        ImGui::InputText("文字列 (例: ABCDE)", imguiAtlasChars_, sizeof(imguiAtlasChars_));

        if (!fontKeys.empty())
        {
            imguiAtlasFontIndex_ = std::clamp(imguiAtlasFontIndex_, 0, static_cast<int>(fontKeys.size()) - 1);
            const char *atlasCurrent = fontKeys[imguiAtlasFontIndex_].c_str();
            if (ImGui::BeginCombo("フォント##atlas", atlasCurrent))
            {
                for (int i = 0; i < static_cast<int>(fontKeys.size()); ++i)
                {
                    const bool selected = (i == imguiAtlasFontIndex_);
                    if (ImGui::Selectable(fontKeys[i].c_str(), selected))
                    {
                        imguiAtlasFontIndex_ = i;
                    }
                    if (selected)
                    {
                        ImGui::SetItemDefaultFocus();
                    }
                }
                ImGui::EndCombo();
            }
        }
        else
        {
            ImGui::TextDisabled("フォントがありません。TextureManager::LoadFontTexture()を呼んでください。");
        }

        // セルサイズ設定
        ImGui::SeparatorText("セルサイズ");
        ImGui::DragInt("セル幅 (px)", &imguiAtlasCellWidth_, 1.0f, 8, 512);
        ImGui::DragInt("セル高さ (px)", &imguiAtlasCellHeight_, 1.0f, 8, 512);

        // 生成される画像の大きさ
        const int charCount = static_cast<int>(strlen(imguiAtlasChars_));
        ImGui::TextDisabled(
            "生成テクスチャサイズ: %d x %d px (%d 文字)",
            imguiAtlasCellWidth_ * charCount,
            imguiAtlasCellHeight_,
            charCount);

        ImGui::DragFloat2("座標##atlas", imguiAtlasPosition_, 1.0f);
        ImGui::ColorEdit4("文字色##atlas", imguiAtlasColor_);

        // アウトライン設定
        ImGui::SeparatorText("アウトライン設定##atlas");
        ImGui::Checkbox("アウトラインを有効にする##atlas", &imguiAtlasOutlineEnabled_);

        if (imguiAtlasOutlineEnabled_)
        {
            ImGui::DragFloat("太さ (px)##atlas", &imguiAtlasOutlineThickness_, 0.5f, 0.5f, 20.0f, "%.1f");
            ImGui::ColorEdit4("アウトライン色##atlas", imguiAtlasOutlineColor_);
        }
        else
        {
            ImGui::BeginDisabled();
            ImGui::DragFloat("太さ (px)##atlas", &imguiAtlasOutlineThickness_, 0.5f, 0.5f, 20.0f, "%.1f");
            ImGui::ColorEdit4("アウトライン色##atlas", imguiAtlasOutlineColor_);
            ImGui::EndDisabled();
        }

        // プレビュー
        DrawPreview(1, fontKeys.empty() ? std::string() : fontKeys[imguiAtlasFontIndex_]);

        ImGui::Separator();

        const bool canCreate = (imguiAtlasSpriteName_[0] != '\0') &&
                               (imguiAtlasChars_[0] != '\0') &&
                               !fontKeys.empty();

        if (!canCreate)
        {
            ImGui::BeginDisabled();
        }
        if (ImGui::Button("アトラススプライトを作成"))
        {
            CreateCharacterAtlasSprite(
                std::string(imguiAtlasSpriteName_),
                std::string(imguiAtlasChars_),
                fontKeys[imguiAtlasFontIndex_],
                imguiAtlasCellWidth_,
                imguiAtlasCellHeight_,
                {imguiAtlasPosition_[0], imguiAtlasPosition_[1]},
                {imguiAtlasColor_[0], imguiAtlasColor_[1], imguiAtlasColor_[2], imguiAtlasColor_[3]},
                imguiAtlasOutlineEnabled_,
                imguiAtlasOutlineThickness_,
                {imguiAtlasOutlineColor_[0], imguiAtlasOutlineColor_[1], imguiAtlasOutlineColor_[2], imguiAtlasOutlineColor_[3]});
        }
        if (!canCreate)
        {
            ImGui::EndDisabled();
        }
    }
#endif // USE_IMGUI
}

// --------------------------------------------------------------------------
// 非公開メソッド
// --------------------------------------------------------------------------

#ifdef USE_IMGUI
void TextRenderer::DrawPreview(int mode, const std::string &fontKey)
{
    // 文字色をプレビューへ乗算（スプライトの色乗算と同じ見た目）
    auto applyTint = [](std::vector<uint8_t> &rgba, const float col[4]) {
        const float r = std::clamp(col[0], 0.0f, 1.0f);
        const float g = std::clamp(col[1], 0.0f, 1.0f);
        const float b = std::clamp(col[2], 0.0f, 1.0f);
        const float a = std::clamp(col[3], 0.0f, 1.0f);
        for (size_t i = 0; i + 3 < rgba.size(); i += 4)
        {
            rgba[i + 0] = static_cast<uint8_t>(rgba[i + 0] * r);
            rgba[i + 1] = static_cast<uint8_t>(rgba[i + 1] * g);
            rgba[i + 2] = static_cast<uint8_t>(rgba[i + 2] * b);
            rgba[i + 3] = static_cast<uint8_t>(rgba[i + 3] * a);
        }
    };

    // 窓の幅と一定の高さに収めて等比表示
    auto drawImage = [](D3D12_GPU_DESCRIPTOR_HANDLE handle, int w, int h) {
        if (handle.ptr == 0 || w <= 0 || h <= 0)
        {
            ImGui::TextDisabled("（テキストを入力するとプレビューされます）");
            return;
        }
        const float avail = ImGui::GetContentRegionAvail().x;
        const float maxW = (avail > 16.0f) ? avail : static_cast<float>(w);
        const float maxH = 160.0f;
        float dispW = static_cast<float>(w);
        float dispH = static_cast<float>(h);
        const float sx = dispW > maxW ? maxW / dispW : 1.0f;
        const float sy = dispH > maxH ? maxH / dispH : 1.0f;
        const float s = std::min(sx, sy);
        dispW *= s;
        dispH *= s;
        // 透明部分が分かるよう枠付きで表示
        ImGui::Image(static_cast<ImTextureID>(handle.ptr), ImVec2(dispW, dispH),
                     ImVec2(0, 0), ImVec2(1, 1));
        ImGui::GetWindowDrawList()->AddRect(
            ImGui::GetItemRectMin(), ImGui::GetItemRectMax(),
            ImGui::GetColorU32(ImVec4(0.4f, 0.4f, 0.45f, 0.8f)));
    };

    ImGui::SeparatorText("プレビュー");

    if (mode == 0)
    {
        // 入力（文章・フォント・色・縁取り）が変わったときだけ再生成
        std::string sig = std::string(imguiText_) + "|" + fontKey + "|" +
                          std::to_string(imguiColor_[0]) + "," + std::to_string(imguiColor_[1]) + "," +
                          std::to_string(imguiColor_[2]) + "," + std::to_string(imguiColor_[3]) + "|" +
                          (imguiOutlineEnabled_ ? "1" : "0") + "," + std::to_string(imguiOutlineThickness_) + "," +
                          std::to_string(imguiOutlineColor_[0]) + "," + std::to_string(imguiOutlineColor_[1]) + "," +
                          std::to_string(imguiOutlineColor_[2]) + "," + std::to_string(imguiOutlineColor_[3]);

        if (imguiText_[0] == '\0' || fontKey.empty())
        {
            textPreviewHandle_.ptr = 0;
            textPreviewSig_.clear();
        }
        else if (sig != textPreviewSig_)
        {
            textPreviewSig_ = sig;
            int w = 0, h = 0;
            std::vector<uint8_t> rgba = BuildTextRGBA(
                imguiText_, fontKey, imguiOutlineEnabled_, imguiOutlineThickness_,
                {imguiOutlineColor_[0], imguiOutlineColor_[1], imguiOutlineColor_[2], imguiOutlineColor_[3]}, w, h);
            if (!rgba.empty())
            {
                applyTint(rgba, imguiColor_);
                textPreviewHandle_ = TextureManager::GetInstance()->UpdateDynamicTexture("__text_preview__", rgba.data(), w, h);
                textPreviewWidth_ = w;
                textPreviewHeight_ = h;
            }
            else
            {
                textPreviewHandle_.ptr = 0;
            }
        }

        drawImage(textPreviewHandle_, textPreviewWidth_, textPreviewHeight_);
        if (textPreviewHandle_.ptr != 0)
        {
            ImGui::TextDisabled("生成サイズ: %d x %d px", textPreviewWidth_, textPreviewHeight_);
        }
    }
    else
    {
        std::string sig = std::string(imguiAtlasChars_) + "|" + fontKey + "|" +
                          std::to_string(imguiAtlasCellWidth_) + "x" + std::to_string(imguiAtlasCellHeight_) + "|" +
                          std::to_string(imguiAtlasColor_[0]) + "," + std::to_string(imguiAtlasColor_[1]) + "," +
                          std::to_string(imguiAtlasColor_[2]) + "," + std::to_string(imguiAtlasColor_[3]) + "|" +
                          (imguiAtlasOutlineEnabled_ ? "1" : "0") + "," + std::to_string(imguiAtlasOutlineThickness_) + "," +
                          std::to_string(imguiAtlasOutlineColor_[0]) + "," + std::to_string(imguiAtlasOutlineColor_[1]) + "," +
                          std::to_string(imguiAtlasOutlineColor_[2]) + "," + std::to_string(imguiAtlasOutlineColor_[3]);

        if (imguiAtlasChars_[0] == '\0' || fontKey.empty())
        {
            atlasPreviewHandle_.ptr = 0;
            atlasPreviewSig_.clear();
        }
        else if (sig != atlasPreviewSig_)
        {
            atlasPreviewSig_ = sig;
            int w = 0, h = 0;
            std::vector<uint8_t> rgba = BuildCharacterAtlasRGBA(
                Utf8ToCodepoints(imguiAtlasChars_), fontKey, imguiAtlasCellWidth_, imguiAtlasCellHeight_,
                imguiAtlasOutlineEnabled_, imguiAtlasOutlineThickness_,
                {imguiAtlasOutlineColor_[0], imguiAtlasOutlineColor_[1], imguiAtlasOutlineColor_[2], imguiAtlasOutlineColor_[3]}, w, h);
            if (!rgba.empty())
            {
                applyTint(rgba, imguiAtlasColor_);
                atlasPreviewHandle_ = TextureManager::GetInstance()->UpdateDynamicTexture("__atlas_preview__", rgba.data(), w, h);
                atlasPreviewWidth_ = w;
                atlasPreviewHeight_ = h;
            }
            else
            {
                atlasPreviewHandle_.ptr = 0;
            }
        }

        drawImage(atlasPreviewHandle_, atlasPreviewWidth_, atlasPreviewHeight_);
        if (atlasPreviewHandle_.ptr != 0)
        {
            ImGui::TextDisabled("生成サイズ: %d x %d px", atlasPreviewWidth_, atlasPreviewHeight_);
        }
    }
}
#endif // USE_IMGUI

std::vector<uint8_t> TextRenderer::BuildTextRGBA(
    const std::string &text,
    const std::string &fontKey,
    bool outlineEnabled,
    float outlineThickness,
    Vector4 outlineColor,
    int &outWidth,
    int &outHeight)
{
    outWidth = 0;
    outHeight = 0;

    const TextureManager::FontData *fontData = TextureManager::GetInstance()->GetFontData(fontKey);
    if (fontData == nullptr || fontData->ttfBuffer == nullptr)
    {
        // LoadFontTexture のサイズとキーのサイズの不一致が主な原因のためキー名を出力
        Logger::Error("Font not loaded for key: \"" + fontKey +
                      "\". LoadFontTexture() のサイズと、キーを作るときのサイズが一致しているか確認すること");
        return {};
    }

    // stb_truetypeの初期化
    stbtt_fontinfo fontInfo;
    if (!stbtt_InitFont(&fontInfo, fontData->ttfBuffer->data(), 0))
    {
        Logger::Error("Failed to init font for key: \"" + fontKey + "\".");
        return {};
    }

    float scale = stbtt_ScaleForPixelHeight(&fontInfo, fontData->fontSize);
    int ascent, descent, lineGap;
    stbtt_GetFontVMetrics(&fontInfo, &ascent, &descent, &lineGap);
    int maxAscent = static_cast<int>(std::round(ascent * scale));
    int maxDescent = static_cast<int>(std::round(-descent * scale));

    const std::vector<uint32_t> codepoints = Utf8ToCodepoints(text);

    // 画像全体の横幅を計算
    float totalWidth = 0.0f;
    for (size_t i = 0; i < codepoints.size(); ++i)
    {
        int advanceWidth, leftSideBearing;
        stbtt_GetCodepointHMetrics(&fontInfo, codepoints[i], &advanceWidth, &leftSideBearing);
        totalWidth += advanceWidth * scale;

        if (i + 1 < codepoints.size())
        {
            totalWidth += stbtt_GetCodepointKernAdvance(&fontInfo, codepoints[i], codepoints[i + 1]) * scale;
        }
    }

    // 縁取りが切れないよう太さ分の余白を上下左右に追加
    const int outlinePad = outlineEnabled ? static_cast<int>(std::ceil(outlineThickness)) : 0;

    const int texWidth = std::max(1, static_cast<int>(std::ceil(totalWidth)) + outlinePad * 2);
    const int texHeight = std::max(1, maxAscent + maxDescent + 2 + outlinePad * 2);

    std::vector<uint8_t> pixels(static_cast<size_t>(texWidth * texHeight * 4), 0);

    // 各文字をビットマップにしてピクセル列へ書き込み
    float cursorX = static_cast<float>(outlinePad);
    for (size_t i = 0; i < codepoints.size(); ++i)
    {
        uint32_t cp = codepoints[i];

        int advanceWidth, leftSideBearing;
        stbtt_GetCodepointHMetrics(&fontInfo, cp, &advanceWidth, &leftSideBearing);

        int x0, y0, x1, y1;
        stbtt_GetCodepointBitmapBox(&fontInfo, cp, scale, scale, &x0, &y0, &x1, &y1);

        int glyphW = x1 - x0;
        int glyphH = y1 - y0;

        // 余白を含めたグリフの描画先
        int dstX = static_cast<int>(std::round(cursorX)) + x0;
        int dstY = maxAscent + y0 + outlinePad;

        if (glyphW > 0 && glyphH > 0)
        {
            std::vector<uint8_t> glyphBitmap(glyphW * glyphH);
            stbtt_MakeCodepointBitmap(&fontInfo, glyphBitmap.data(), glyphW, glyphH, glyphW, scale, scale, cp);

            for (int gy = 0; gy < glyphH; ++gy)
            {
                for (int gx = 0; gx < glyphW; ++gx)
                {
                    int px = dstX + gx;
                    int py = dstY + gy;
                    if (px < 0 || px >= texWidth || py < 0 || py >= texHeight)
                        continue;

                    uint8_t alpha = glyphBitmap[gy * glyphW + gx];
                    if (alpha > 0)
                    {
                        int dstIdx = (py * texWidth + px) * 4;
                        pixels[dstIdx + 0] = 255;
                        pixels[dstIdx + 1] = 255;
                        pixels[dstIdx + 2] = 255;
                        pixels[dstIdx + 3] = std::max(pixels[dstIdx + 3], alpha);
                    }
                }
            }
        }

        cursorX += advanceWidth * scale;
        if (i + 1 < codepoints.size())
        {
            cursorX += stbtt_GetCodepointKernAdvance(&fontInfo, cp, codepoints[i + 1]) * scale;
        }
    }

    // 縁取り（グリフを膨張させて外周に色を合成）
    if (outlineEnabled && outlineThickness > 0.0f)
    {
        const int radius = static_cast<int>(std::ceil(outlineThickness));

        // 縁取りになるピクセルの印
        std::vector<uint8_t> outlineMask(static_cast<size_t>(texWidth * texHeight), 0);

        // 半径 outlineThickness 以内にグリフがある空きピクセルを縁取りの候補に設定
        for (int y = 0; y < texHeight; ++y)
        {
            for (int x = 0; x < texWidth; ++x)
            {
                const int selfIdx = (y * texWidth + x) * 4;

                // グリフの上は縁取り不要
                if (pixels[selfIdx + 3] > 0)
                    continue;

                // 半径内のグリフを探索
                bool hasNeighbor = false;
                for (int dy = -radius; dy <= radius && !hasNeighbor; ++dy)
                {
                    for (int dx = -radius; dx <= radius && !hasNeighbor; ++dx)
                    {
                        // 円形にするため距離で判定
                        const float dist = std::sqrt(static_cast<float>(dx * dx + dy * dy));
                        if (dist > outlineThickness)
                            continue;

                        const int nx = x + dx;
                        const int ny = y + dy;
                        if (nx < 0 || nx >= texWidth || ny < 0 || ny >= texHeight)
                            continue;

                        const int nIdx = (ny * texWidth + nx) * 4;
                        if (pixels[nIdx + 3] > 0)
                            hasNeighbor = true;
                    }
                }

                if (hasNeighbor)
                {
                    outlineMask[y * texWidth + x] = 255;
                }
            }
        }

        // 縁取りの色を書き込み（グリフの上は上書きしない）
        const uint8_t outR = static_cast<uint8_t>(std::clamp(outlineColor.x, 0.0f, 1.0f) * 255.0f);
        const uint8_t outG = static_cast<uint8_t>(std::clamp(outlineColor.y, 0.0f, 1.0f) * 255.0f);
        const uint8_t outB = static_cast<uint8_t>(std::clamp(outlineColor.z, 0.0f, 1.0f) * 255.0f);
        const uint8_t outA = static_cast<uint8_t>(std::clamp(outlineColor.w, 0.0f, 1.0f) * 255.0f);

        for (int y = 0; y < texHeight; ++y)
        {
            for (int x = 0; x < texWidth; ++x)
            {
                if (outlineMask[y * texWidth + x] == 0)
                    continue;

                const int idx = (y * texWidth + x) * 4;
                // グリフの上は上書きしない
                if (pixels[idx + 3] > 0)
                    continue;

                pixels[idx + 0] = outR;
                pixels[idx + 1] = outG;
                pixels[idx + 2] = outB;
                pixels[idx + 3] = outA;
            }
        }
    }

    outWidth = texWidth;
    outHeight = texHeight;
    return pixels;
}

std::string TextRenderer::RenderTextToFile(
    const std::string &spriteName,
    const std::string &text,
    const std::string &fontKey,
    bool outlineEnabled,
    float outlineThickness,
    Vector4 outlineColor)
{
    int texWidth = 0;
    int texHeight = 0;
    const std::vector<uint8_t> pixels = BuildTextRGBA(text, fontKey, outlineEnabled, outlineThickness, outlineColor, texWidth, texHeight);
    return SavePng(spriteName, pixels, texWidth, texHeight);
}

std::string TextRenderer::SavePng(const std::string &spriteName, const std::vector<uint8_t> &pixels, int width, int height)
{
    if (pixels.empty() || width <= 0 || height <= 0)
    {
        return {};
    }
    EnsureOutputDirectory();

    DirectX::ScratchImage scratchImage;
    if (FAILED(scratchImage.Initialize2D(DXGI_FORMAT_R8G8B8A8_UNORM,
                                         static_cast<size_t>(width), static_cast<size_t>(height), 1, 1)))
    {
        return {};
    }
    const DirectX::Image *img = scratchImage.GetImages();
    for (int y = 0; y < height; ++y)
    {
        std::memcpy(
            img->pixels + y * img->rowPitch,
            pixels.data() + static_cast<size_t>(y) * width * 4,
            static_cast<size_t>(width) * 4);
    }

    const std::string fileName = spriteName + ".png";
    const std::wstring filePath = StringUtility::ConvertString(kSaveFolder + "/" + fileName);
    if (FAILED(DirectX::SaveToWICFile(*img, DirectX::WIC_FLAGS_NONE, GUID_ContainerFormatPng, filePath.c_str())))
    {
        Logger::Error("Failed to save text image: \"" + fileName + "\".");
        return {};
    }

    // 起動時に読み込んだ前回の PNG を置き換えるため読み直し
    const std::string loadPath = kSaveFolderRelative + "/" + fileName;
    TextureManager::GetInstance()->ReloadTexture(loadPath);
    return loadPath;
}

std::vector<uint8_t> TextRenderer::BuildCharacterAtlasRGBA(
    const std::vector<uint32_t> &codepoints,
    const std::string &fontKey,
    int cellWidth,
    int cellHeight,
    bool outlineEnabled,
    float outlineThickness,
    Vector4 outlineColor,
    int &outWidth,
    int &outHeight)
{
    outWidth = 0;
    outHeight = 0;

    if (codepoints.empty() || cellWidth <= 0 || cellHeight <= 0)
    {
        return {};
    }

    const TextureManager::FontData *fontData = TextureManager::GetInstance()->GetFontData(fontKey);
    if (fontData == nullptr || fontData->ttfBuffer == nullptr)
    {
        return {};
    }

    // stb_truetypeの初期化
    stbtt_fontinfo fontInfo;
    if (!stbtt_InitFont(&fontInfo, fontData->ttfBuffer->data(), 0))
    {
        return {};
    }

    const float scale = stbtt_ScaleForPixelHeight(&fontInfo, fontData->fontSize);
    int ascent, descent, lineGap;
    stbtt_GetFontVMetrics(&fontInfo, &ascent, &descent, &lineGap);
    const int scaledAscent = static_cast<int>(std::round(ascent * scale));
    const int scaledDescent = static_cast<int>(std::round(-descent * scale));
    const int textBlockHeight = scaledAscent + scaledDescent;

    // 縁取りがセルの端で切れないよう半径分の余白を確保
    const int outlineRadius = outlineEnabled ? static_cast<int>(std::ceil(outlineThickness)) : 0;
    const int effectiveCellWidth = cellWidth - outlineRadius * 2;
    const int effectiveCellHeight = cellHeight - outlineRadius * 2;

    // セル内のベースライン（余白の内側で上下中央揃え）
    const int verticalOffset = outlineRadius + std::max(0, (effectiveCellHeight - textBlockHeight) / 2);
    const int baselineY = verticalOffset + scaledAscent;

    const int numChars = static_cast<int>(codepoints.size());
    const int atlasWidth = cellWidth * numChars;
    const int atlasHeight = cellHeight;

    // アトラス全体のピクセル列（透明で初期化）
    std::vector<uint8_t> atlasPixels(static_cast<size_t>(atlasWidth * atlasHeight * 4), 0);

    // 縁取りの色をバイト値に変換
    const uint8_t outR = static_cast<uint8_t>(std::clamp(outlineColor.x, 0.0f, 1.0f) * 255.0f);
    const uint8_t outG = static_cast<uint8_t>(std::clamp(outlineColor.y, 0.0f, 1.0f) * 255.0f);
    const uint8_t outB = static_cast<uint8_t>(std::clamp(outlineColor.z, 0.0f, 1.0f) * 255.0f);
    const uint8_t outA = static_cast<uint8_t>(std::clamp(outlineColor.w, 0.0f, 1.0f) * 255.0f);

    for (int ci = 0; ci < numChars; ++ci)
    {
        const uint32_t cp = codepoints[ci];

        int advanceWidth, leftSideBearing;
        stbtt_GetCodepointHMetrics(&fontInfo, cp, &advanceWidth, &leftSideBearing);
        const float glyphAdvance = advanceWidth * scale;

        // グリフの矩形（スケール済み）
        int x0, y0, x1, y1;
        stbtt_GetCodepointBitmapBox(&fontInfo, cp, scale, scale, &x0, &y0, &x1, &y1);
        const int glyphW = x1 - x0;
        const int glyphH = y1 - y0;

        // 余白の内側でアドバンス幅を左右中央に配置
        const int cellOffsetX = outlineRadius +
                                static_cast<int>(std::round((effectiveCellWidth - glyphAdvance) / 2.0f)) + x0;
        // 上下はベースライン基準
        const int cellOffsetY = baselineY + y0;

        // セル1つ分のピクセル列
        std::vector<uint8_t> cellPixels(static_cast<size_t>(cellWidth * cellHeight * 4), 0);

        // グリフをセルへ書き込み
        if (glyphW > 0 && glyphH > 0)
        {
            std::vector<uint8_t> glyphBitmap(static_cast<size_t>(glyphW * glyphH));
            stbtt_MakeCodepointBitmap(&fontInfo, glyphBitmap.data(), glyphW, glyphH, glyphW, scale, scale, cp);

            for (int gy = 0; gy < glyphH; ++gy)
            {
                for (int gx = 0; gx < glyphW; ++gx)
                {
                    const int px = cellOffsetX + gx;
                    const int py = cellOffsetY + gy;
                    if (px < 0 || px >= cellWidth || py < 0 || py >= cellHeight)
                        continue;

                    const uint8_t alpha = glyphBitmap[gy * glyphW + gx];
                    if (alpha > 0)
                    {
                        const int idx = (py * cellWidth + px) * 4;
                        cellPixels[idx + 0] = 255;
                        cellPixels[idx + 1] = 255;
                        cellPixels[idx + 2] = 255;
                        cellPixels[idx + 3] = std::max(cellPixels[idx + 3], alpha);
                    }
                }
            }
        }

        // 縁取り（隣のセルへはみ出さないようセル単位で処理）
        if (outlineEnabled && outlineThickness > 0.0f)
        {
            std::vector<uint8_t> outlineMask(static_cast<size_t>(cellWidth * cellHeight), 0);

            // 縁取りの候補を収集
            for (int y = 0; y < cellHeight; ++y)
            {
                for (int x = 0; x < cellWidth; ++x)
                {
                    // グリフの上は縁取り不要
                    if (cellPixels[(y * cellWidth + x) * 4 + 3] > 0)
                        continue;

                    bool hasNeighbor = false;
                    for (int dy = -outlineRadius; dy <= outlineRadius && !hasNeighbor; ++dy)
                    {
                        for (int dx = -outlineRadius; dx <= outlineRadius && !hasNeighbor; ++dx)
                        {
                            // 円形にするため距離で判定
                            const float dist = std::sqrt(static_cast<float>(dx * dx + dy * dy));
                            if (dist > outlineThickness)
                                continue;

                            const int nx = x + dx;
                            const int ny = y + dy;
                            if (nx < 0 || nx >= cellWidth || ny < 0 || ny >= cellHeight)
                                continue;

                            if (cellPixels[(ny * cellWidth + nx) * 4 + 3] > 0)
                                hasNeighbor = true;
                        }
                    }

                    if (hasNeighbor)
                    {
                        outlineMask[y * cellWidth + x] = 255;
                    }
                }
            }

            // 縁取りの色を書き込み（グリフの上は上書きしない）
            for (int y = 0; y < cellHeight; ++y)
            {
                for (int x = 0; x < cellWidth; ++x)
                {
                    if (outlineMask[y * cellWidth + x] == 0)
                        continue;

                    const int idx = (y * cellWidth + x) * 4;
                    if (cellPixels[idx + 3] > 0)
                        continue;

                    cellPixels[idx + 0] = outR;
                    cellPixels[idx + 1] = outG;
                    cellPixels[idx + 2] = outB;
                    cellPixels[idx + 3] = outA;
                }
            }
        }

        // セルをアトラスの対応する位置へコピー
        const int cellStartX = ci * cellWidth;
        for (int y = 0; y < cellHeight; ++y)
        {
            const int srcRowStart = y * cellWidth;
            const int dstRowStart = y * atlasWidth + cellStartX;
            for (int x = 0; x < cellWidth; ++x)
            {
                const int srcIdx = (srcRowStart + x) * 4;
                const int dstIdx = (dstRowStart + x) * 4;
                atlasPixels[dstIdx + 0] = cellPixels[srcIdx + 0];
                atlasPixels[dstIdx + 1] = cellPixels[srcIdx + 1];
                atlasPixels[dstIdx + 2] = cellPixels[srcIdx + 2];
                atlasPixels[dstIdx + 3] = cellPixels[srcIdx + 3];
            }
        }
    }

    outWidth = atlasWidth;
    outHeight = atlasHeight;
    return atlasPixels;
}

std::string TextRenderer::RenderCharacterAtlasToFile(
    const std::string &spriteName,
    const std::vector<uint32_t> &codepoints,
    const std::string &fontKey,
    int cellWidth,
    int cellHeight,
    bool outlineEnabled,
    float outlineThickness,
    Vector4 outlineColor)
{
    int atlasWidth = 0;
    int atlasHeight = 0;
    const std::vector<uint8_t> atlasPixels = BuildCharacterAtlasRGBA(
        codepoints, fontKey, cellWidth, cellHeight,
        outlineEnabled, outlineThickness, outlineColor, atlasWidth, atlasHeight);
    return SavePng(spriteName, atlasPixels, atlasWidth, atlasHeight);
}

void TextRenderer::EnsureOutputDirectory()
{
    const std::filesystem::path dir(kSaveFolder);
    if (!std::filesystem::exists(dir))
    {
        std::filesystem::create_directories(dir);
    }
}
} // namespace Hagine
