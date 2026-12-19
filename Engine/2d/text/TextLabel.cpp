#include "TextLabel.h"
#include "DirectXCommon.h"
#include "WinApp.h"
#include <DirectXTex/DirectXTex.h>
#include <asset/AssetPath.h>
#include <debug/log/Logger.h>
#include <graphics/pipeline/PipelineManager.h>
#include <graphics/texture/TextureManager.h>
#include <imgui/imstb_truetype.h>
#include <string/StringUtility.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <unordered_map>
#include <vector>

namespace Hagine {
namespace {

constexpr float kMinFontSize = 1.0f; // 文字の大きさの下限 [px]

/// <summary>
/// UTF-8 の文字列からパスを作成
/// </summary>
std::filesystem::path Utf8Path(const std::string &text)
{
    return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

/// <summary>
/// フォントファイルの読み込み（一度読んだ物は使い回す）
/// </summary>
const std::vector<uint8_t> *LoadFontData(const std::string &file)
{
    static std::unordered_map<std::string, std::vector<uint8_t>> cache;
    auto it = cache.find(file);
    if (it == cache.end())
    {
        std::vector<uint8_t> data;
        std::ifstream stream(Utf8Path(AssetPath::Font(file)), std::ios::binary);
        if (stream)
        {
            data.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
        }
        if (data.empty())
        {
            Logger::Error("TextLabel: フォントを読み込めません \"" + file + "\"");
        }
        it = cache.emplace(file, std::move(data)).first;
    }
    return it->second.empty() ? nullptr : &it->second;
}

/// <summary>
/// UTF-8 をコードポイント列へ変換（CR は除く）
/// </summary>
std::vector<uint32_t> DecodeUtf8(const std::string &text)
{
    const std::wstring wide = StringUtility::ConvertString(text);
    std::vector<uint32_t> codepoints;
    codepoints.reserve(wide.size());
    for (size_t i = 0; i < wide.size(); ++i)
    {
        uint32_t cp = static_cast<uint32_t>(wide[i]);
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < wide.size())
        {
            const uint32_t low = static_cast<uint32_t>(wide[i + 1]);
            if (low >= 0xDC00 && low <= 0xDFFF)
            {
                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                ++i;
            }
        }
        if (cp != '\r')
        {
            codepoints.push_back(cp);
        }
    }
    return codepoints;
}

/// <summary>
/// 配置済みの文字1つ
/// </summary>
struct PlacedGlyph
{
    int glyph = 0;  // フォント内の字形の番号
    float x = 0.0f; // 行頭からの送りの位置 [px]
    int line = 0;   // 行番号
};

/// <summary>
/// 文字列の配置結果
/// </summary>
struct TextLayout
{
    stbtt_fontinfo font{};           // フォント
    float scale = 0.0f;              // フォント単位から px への倍率
    float ascent = 0.0f;             // 基準線から上端まで [px]
    float lineHeight = 0.0f;         // 行の間隔 [px]
    std::vector<PlacedGlyph> glyphs; // 配置済みの文字
    Vector2 size = {0.0f, 0.0f};     // 文字の範囲の大きさ [px]
};

/// <summary>
/// 文字列を行ごとに配置
/// </summary>
/// <returns>bool: フォントが使えれば true</returns>
bool LayoutText(const std::string &text, const std::string &fontFile, float fontSize, TextLayout &layout)
{
    const std::vector<uint8_t> *fontData = LoadFontData(fontFile);
    if (!fontData || stbtt_InitFont(&layout.font, fontData->data(), stbtt_GetFontOffsetForIndex(fontData->data(), 0)) == 0)
    {
        return false;
    }

    // 行の高さ
    layout.scale = stbtt_ScaleForPixelHeight(&layout.font, fontSize);
    int ascent = 0;
    int descent = 0;
    int lineGap = 0;
    stbtt_GetFontVMetrics(&layout.font, &ascent, &descent, &lineGap);
    layout.ascent = ascent * layout.scale;
    layout.lineHeight = (ascent - descent + lineGap) * layout.scale;
    const float boxHeight = (ascent - descent) * layout.scale;

    // 文字の送り
    const std::vector<uint32_t> codepoints = DecodeUtf8(text);
    float penX = 0.0f;
    float maxWidth = 0.0f;
    int line = 0;
    int prevGlyph = 0;
    for (uint32_t cp : codepoints)
    {
        if (cp == '\n')
        {
            maxWidth = (std::max)(maxWidth, penX);
            penX = 0.0f;
            prevGlyph = 0;
            ++line;
            continue;
        }
        const int glyph = stbtt_FindGlyphIndex(&layout.font, static_cast<int>(cp));
        if (prevGlyph != 0)
        {
            penX += stbtt_GetGlyphKernAdvance(&layout.font, prevGlyph, glyph) * layout.scale;
        }
        layout.glyphs.push_back({glyph, penX, line});
        int advance = 0;
        int bearing = 0;
        stbtt_GetGlyphHMetrics(&layout.font, glyph, &advance, &bearing);
        penX += advance * layout.scale;
        prevGlyph = glyph;
    }
    maxWidth = (std::max)(maxWidth, penX);
    layout.size = {maxWidth, line * layout.lineHeight + boxHeight};
    return true;
}

} // namespace

TextLabel::TextLabel() = default;

TextLabel::~TextLabel()
{
    ReleaseTexture();

    // 頂点・定数バッファを GPU の使用後に解放
    DirectXCommon *pDxCommon = DirectXCommon::GetInstance();
    for (uint32_t frame = 0; frame < FrameUploadBuffer::kFrameCount; ++frame)
    {
        if (vertexBuffer_.IsCreated())
        {
            pDxCommon->ReleaseLater(vertexBuffer_.GetResource(frame));
        }
        if (constantBuffer_.IsCreated())
        {
            pDxCommon->ReleaseLater(constantBuffer_.GetResource(frame));
        }
    }
}

void TextLabel::Initialize(const std::string &text, const Vector2 &position, float fontSize)
{
    text_ = text;
    position_ = position;
    fontSize_ = (std::max)(fontSize, kMinFontSize);
    dirty_ = true;
    sizeDirty_ = true;
}

// ============================================================
//  設定
// ============================================================

void TextLabel::SetText(const std::string &text)
{
    if (text == text_)
    {
        return;
    }
    text_ = text;
    dirty_ = true;
    sizeDirty_ = true;
}

void TextLabel::SetFont(const std::string &font)
{
    if (font == font_)
    {
        return;
    }
    font_ = font;
    dirty_ = true;
    sizeDirty_ = true;
}

void TextLabel::SetFontSize(float fontSize)
{
    fontSize = (std::max)(fontSize, kMinFontSize);
    if (fontSize == fontSize_)
    {
        return;
    }
    fontSize_ = fontSize;
    dirty_ = true;
    sizeDirty_ = true;
}

void TextLabel::SetColor(const Vector4 &color)
{
    if (color.x != color_.x || color.y != color_.y || color.z != color_.z)
    {
        dirty_ = true;
    }
    color_ = color;
}

void TextLabel::SetOutline(float thickness, const Vector4 &color)
{
    thickness = (std::max)(thickness, 0.0f);
    if (thickness == outlineThickness_ && color.x == outlineColor_.x && color.y == outlineColor_.y &&
        color.z == outlineColor_.z && color.w == outlineColor_.w)
    {
        return;
    }
    outlineThickness_ = thickness;
    outlineColor_ = color;
    dirty_ = true;
}

Vector2 TextLabel::GetSize() const
{
    if (sizeDirty_)
    {
        TextLayout layout;
        size_ = (!text_.empty() && LayoutText(text_, font_, fontSize_, layout)) ? layout.size : Vector2{0.0f, 0.0f};
        sizeDirty_ = false;
    }
    return size_;
}

// ============================================================
//  画像の作成
// ============================================================

void TextLabel::Rebuild()
{
    ReleaseTexture();
    dirty_ = false;

    TextLayout layout;
    if (text_.empty() || !LayoutText(text_, font_, fontSize_, layout))
    {
        size_ = {0.0f, 0.0f};
        sizeDirty_ = false;
        return;
    }
    size_ = layout.size;
    sizeDirty_ = false;

    // 文字ごとの画像の範囲
    struct GlyphBox
    {
        int glyph = 0;       // 字形の番号
        float shiftX = 0.0f; // 1px 未満のずれ
        int x = 0;           // 文字の範囲の左上からの左 [px]
        int y = 0;           // 文字の範囲の左上からの上 [px]
        int width = 0;       // 幅 [px]
        int height = 0;      // 高さ [px]
    };
    std::vector<GlyphBox> boxes;
    boxes.reserve(layout.glyphs.size());
    int minX = 0;
    int minY = 0;
    int maxX = static_cast<int>(std::ceil(layout.size.x));
    int maxY = static_cast<int>(std::ceil(layout.size.y));
    for (const PlacedGlyph &placed : layout.glyphs)
    {
        GlyphBox box;
        box.glyph = placed.glyph;
        const float penX = std::floor(placed.x);
        box.shiftX = placed.x - penX;
        int x0 = 0;
        int y0 = 0;
        int x1 = 0;
        int y1 = 0;
        stbtt_GetGlyphBitmapBoxSubpixel(&layout.font, placed.glyph, layout.scale, layout.scale, box.shiftX, 0.0f, &x0, &y0, &x1, &y1);
        box.width = x1 - x0;
        box.height = y1 - y0;
        if (box.width <= 0 || box.height <= 0)
        {
            continue;
        }
        const int baseline = static_cast<int>(std::round(layout.ascent + placed.line * layout.lineHeight));
        box.x = static_cast<int>(penX) + x0;
        box.y = baseline + y0;
        minX = (std::min)(minX, box.x);
        minY = (std::min)(minY, box.y);
        maxX = (std::max)(maxX, box.x + box.width);
        maxY = (std::max)(maxY, box.y + box.height);
        boxes.push_back(box);
    }

    // 画像の大きさ（縁取りの分の余白を含む）
    const int pad = static_cast<int>(std::ceil(outlineThickness_)) + 1;
    const int originX = pad - minX;
    const int originY = pad - minY;
    const int width = maxX - minX + pad * 2;
    const int height = maxY - minY + pad * 2;

    // 文字の濃さ
    std::vector<uint8_t> coverage(static_cast<size_t>(width) * height, 0);
    std::vector<uint8_t> bitmap;
    for (const GlyphBox &box : boxes)
    {
        bitmap.assign(static_cast<size_t>(box.width) * box.height, 0);
        stbtt_MakeGlyphBitmapSubpixel(&layout.font, bitmap.data(), box.width, box.height, box.width, layout.scale, layout.scale, box.shiftX, 0.0f, box.glyph);
        for (int gy = 0; gy < box.height; ++gy)
        {
            const int py = originY + box.y + gy;
            for (int gx = 0; gx < box.width; ++gx)
            {
                const int px = originX + box.x + gx;
                uint8_t &dst = coverage[static_cast<size_t>(py) * width + px];
                dst = (std::max)(dst, bitmap[static_cast<size_t>(gy) * box.width + gx]);
            }
        }
    }

    // 縁取りの濃さ（半径内の文字の濃さの最大）
    const bool hasOutline = outlineThickness_ > 0.0f && outlineColor_.w > 0.0f;
    std::vector<float> outline;
    if (hasOutline)
    {
        const int radius = static_cast<int>(std::ceil(outlineThickness_));
        struct KernelTap
        {
            int dx = 0;          // 横のずれ
            int dy = 0;          // 縦のずれ
            float weight = 0.0f; // 円の縁でのぼかし
        };
        std::vector<KernelTap> kernel;
        for (int dy = -radius; dy <= radius; ++dy)
        {
            for (int dx = -radius; dx <= radius; ++dx)
            {
                const float distance = std::sqrt(static_cast<float>(dx * dx + dy * dy));
                const float weight = std::clamp(outlineThickness_ + 0.5f - distance, 0.0f, 1.0f);
                if (weight > 0.0f)
                {
                    kernel.push_back({dx, dy, weight});
                }
            }
        }
        outline.assign(coverage.size(), 0.0f);
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                float value = 0.0f;
                for (const KernelTap &tap : kernel)
                {
                    const int nx = x + tap.dx;
                    const int ny = y + tap.dy;
                    if (nx < 0 || nx >= width || ny < 0 || ny >= height)
                    {
                        continue;
                    }
                    value = (std::max)(value, coverage[static_cast<size_t>(ny) * width + nx] / 255.0f * tap.weight);
                    if (value >= 1.0f)
                    {
                        break;
                    }
                }
                outline[static_cast<size_t>(y) * width + x] = value;
            }
        }
    }

    // 文字と縁取りを合成
    const float textR = std::clamp(color_.x, 0.0f, 1.0f);
    const float textG = std::clamp(color_.y, 0.0f, 1.0f);
    const float textB = std::clamp(color_.z, 0.0f, 1.0f);
    const float outlineR = std::clamp(outlineColor_.x, 0.0f, 1.0f);
    const float outlineG = std::clamp(outlineColor_.y, 0.0f, 1.0f);
    const float outlineB = std::clamp(outlineColor_.z, 0.0f, 1.0f);
    const float outlineA = std::clamp(outlineColor_.w, 0.0f, 1.0f);
    std::vector<uint8_t> pixels(coverage.size() * 4, 0);
    for (size_t i = 0; i < coverage.size(); ++i)
    {
        const float glyphAlpha = coverage[i] / 255.0f;
        const float outlineAlpha = hasOutline ? outline[i] * outlineA * (1.0f - glyphAlpha) : 0.0f;
        const float alpha = glyphAlpha + outlineAlpha;
        float r = hasOutline ? outlineR : textR;
        float g = hasOutline ? outlineG : textG;
        float b = hasOutline ? outlineB : textB;
        if (alpha > 0.0f)
        {
            r = (textR * glyphAlpha + outlineR * outlineAlpha) / alpha;
            g = (textG * glyphAlpha + outlineG * outlineAlpha) / alpha;
            b = (textB * glyphAlpha + outlineB * outlineAlpha) / alpha;
        }
        pixels[i * 4 + 0] = static_cast<uint8_t>(std::round(r * 255.0f));
        pixels[i * 4 + 1] = static_cast<uint8_t>(std::round(g * 255.0f));
        pixels[i * 4 + 2] = static_cast<uint8_t>(std::round(b * 255.0f));
        pixels[i * 4 + 3] = static_cast<uint8_t>(std::round(std::clamp(alpha, 0.0f, 1.0f) * 255.0f));
    }

    // GPU へ送信
    SrvManager *pSrvManager = TextureManager::GetInstance()->GetSrvManager();
    if (!pSrvManager || !pSrvManager->CanAllocate())
    {
        return;
    }
    DirectX::TexMetadata metadata{};
    metadata.width = static_cast<size_t>(width);
    metadata.height = static_cast<size_t>(height);
    metadata.depth = 1;
    metadata.arraySize = 1;
    metadata.mipLevels = 1;
    metadata.format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    metadata.dimension = DirectX::TEX_DIMENSION_TEXTURE2D;
    DirectX::ScratchImage scratchImage;
    if (FAILED(scratchImage.Initialize2D(metadata.format, metadata.width, metadata.height, 1, 1)))
    {
        return;
    }
    const DirectX::Image *image = scratchImage.GetImages();
    for (int y = 0; y < height; ++y)
    {
        std::memcpy(image->pixels + y * image->rowPitch, pixels.data() + static_cast<size_t>(y) * width * 4, static_cast<size_t>(width) * 4);
    }
    DirectXCommon *pDxCommon = DirectXCommon::GetInstance();
    texture_ = pDxCommon->CreateTextureResource(metadata);
    pDxCommon->ReleaseLater(pDxCommon->UploadTextureData(texture_, scratchImage));
    srvIndex_ = pSrvManager->Allocate();
    pSrvManager->CreateSRVforTexture2D(srvIndex_, texture_.Get(), metadata, 1);

    imageSize_ = {static_cast<float>(width), static_cast<float>(height)};
    textOffset_ = {static_cast<float>(originX), static_cast<float>(originY)};
}

void TextLabel::ReleaseTexture()
{
    if (texture_)
    {
        DirectXCommon::GetInstance()->ReleaseLater(texture_);
        texture_.Reset();
    }
    if (srvIndex_ != 0)
    {
        if (SrvManager *pSrvManager = TextureManager::GetInstance()->GetSrvManager())
        {
            pSrvManager->FreeDeferred(srvIndex_);
        }
        srvIndex_ = 0;
    }
}

// ============================================================
//  描画
// ============================================================

void TextLabel::Draw()
{
    if (dirty_)
    {
        Rebuild();
    }
    if (!texture_ || srvIndex_ == 0 || color_.w <= 0.0f)
    {
        return;
    }
    if (!vertexBuffer_.IsCreated())
    {
        vertexBuffer_.Create(sizeof(Vertex) * 6);
    }
    if (!constantBuffer_.IsCreated())
    {
        constantBuffer_.Create(256);
    }

    // 画像の四隅（画素に合わせて丸める）
    const Vector2 size = GetSize();
    const float left = std::round(position_.x - anchorPoint_.x * size.x) - textOffset_.x;
    const float top = std::round(position_.y - anchorPoint_.y * size.y) - textOffset_.y;
    const float right = left + imageSize_.x;
    const float bottom = top + imageSize_.y;
    const Vector4 vertexColor = {1.0f, 1.0f, 1.0f, color_.w};
    const Vertex corners[4] = {
        {{left, top}, {0.0f, 0.0f}, vertexColor},
        {{right, top}, {1.0f, 0.0f}, vertexColor},
        {{right, bottom}, {1.0f, 1.0f}, vertexColor},
        {{left, bottom}, {0.0f, 1.0f}, vertexColor},
    };
    static constexpr int kTriangleCorners[6] = {0, 1, 2, 0, 2, 3};
    Vertex *vertices = vertexBuffer_.GetData<Vertex>();
    for (int i = 0; i < 6; ++i)
    {
        vertices[i] = corners[kTriangleCorners[i]];
    }
    *constantBuffer_.GetData<Vector2>() = {static_cast<float>(WinApp::GetVirtualWidth()), static_cast<float>(WinApp::GetVirtualHeight())};

    // 描画
    PipelineManager *pPipelineManager = PipelineManager::GetInstance();
    pPipelineManager->DrawCommonSetting(PipelineType::Bubble, BlendMode::Normal);
    const ShaderRootSignature *rootSignature = pPipelineManager->GetCurrentRootSignature();
    if (!rootSignature)
    {
        return;
    }
    ID3D12GraphicsCommandList *pCommandList = DirectXCommon::GetInstance()->GetCommandList().Get();
    pCommandList->SetGraphicsRootConstantBufferView(rootSignature->GetCbvIndex(0), constantBuffer_.Commit());
    D3D12_VERTEX_BUFFER_VIEW view{};
    view.BufferLocation = vertexBuffer_.Commit();
    view.SizeInBytes = static_cast<UINT>(sizeof(Vertex) * 6);
    view.StrideInBytes = sizeof(Vertex);
    pCommandList->IASetVertexBuffers(0, 1, &view);
    pCommandList->SetGraphicsRootDescriptorTable(rootSignature->GetSrvIndex(0), TextureManager::GetInstance()->GetSrvManager()->GetGPUDescriptorHandle(srvIndex_));
    pCommandList->DrawInstanced(6, 1, 0, 0);
}

} // namespace Hagine
