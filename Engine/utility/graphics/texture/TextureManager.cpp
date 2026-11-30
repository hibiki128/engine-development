// stb_truetypeの実装をこのファイルでのみ行う
#define STB_TRUETYPE_IMPLEMENTATION
#include "TextureManager.h"
#include "DirectXCommon.h"
#include <asset/AssetPath.h>
#include <asset/AssetReport.h>
#include "utility/debug/imgui/ImGuiNotification.h"
#include <debug/log/Logger.h>
#include <string/StringUtility.h>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

// SRVインデックスのオフセット（=1）。エンジン共通の規約に合わせる。
// SrvManager::Allocate() で予約した r に対し、実際の書き込みは r+1（先頭1枠を空ける）。
// この +1 規約はエンジン全体で使われており（Sprite/Skin/Particle 各種/RendererBuffer 等）、
// ここだけ変えると他の +1 利用箇所と衝突するため 1 のまま維持すること。
namespace Hagine {
uint32_t TextureManager::kSRVIndexTop = 1;

bool TextureManager::LoadImageFile(const std::string &relPath, DirectX::ScratchImage &outImage)
{
    const std::string fullPath = AssetPath::Image(relPath);
    DirectX::ScratchImage image{};
    const std::wstring filePathW = StringUtility::ConvertString(fullPath);
    HRESULT hr;
    if (filePathW.ends_with(L".dds"))
    {
        isDDS_ = true;
        hr = DirectX::LoadFromDDSFile(filePathW.c_str(), DirectX::DDS_FLAGS_NONE, nullptr, image);
    }
    else
    {
        isDDS_ = false;
        hr = DirectX::LoadFromWICFile(filePathW.c_str(), DirectX::WIC_FLAGS_FORCE_SRGB, nullptr, image);
    }
    if (FAILED(hr))
    {
        char hrText[16] = {};
        snprintf(hrText, sizeof(hrText), "0x%08X", static_cast<unsigned int>(hr));
        AssetReport::Failed("テクスチャ", fullPath, std::string("対応していない形式か、壊れている可能性があります (HRESULT=") + hrText + ")",
                            AssetReport::SuggestOtherRoot("images", relPath));
        return false;
    }

    // 圧縮フォーマットはそのまま、それ以外はミップマップを作る
    if (DirectX::IsCompressed(image.GetMetadata().format))
    {
        outImage = std::move(image);
        return true;
    }

    DirectX::ScratchImage mipImages{};
    hr = DirectX::GenerateMipMaps(image.GetImages(), image.GetImageCount(), image.GetMetadata(), DirectX::TEX_FILTER_SRGB, 4, mipImages);
    outImage = SUCCEEDED(hr) ? std::move(mipImages) : std::move(image);
    return true;
}

void TextureManager::RetireResources(TextureData &data)
{
    // 直前のリソースはGPUが参照中の可能性があるため、すぐには捨てずフレーム番号を付けて取っておく。
    // 「直近N個だけ残す」だと1フレームでまとめて差し替えたときに古い方から即解放されてしまい、
    // まだ実行されていないコマンドリストが参照していると即座にデバイスが飛ぶ
    if (data.resource)
        retiredResources_.push_back({data.resource, frameCounter_});
    if (data.intermediateResource)
        retiredResources_.push_back({data.intermediateResource, frameCounter_});
}

void TextureManager::EndFrame()
{
    ++frameCounter_;

    // 退避してから kRetireFrames 経ったものは、GPUが使い終わっているとみなして解放する
    std::erase_if(retiredResources_, [this](const RetiredResource &retired) {
        return retired.frame + kRetireFrames <= frameCounter_;
    });
}

void TextureManager::LoadTexture(const std::string &filePath)
{
    // 相対パスから実パス(＝マップキー)を作る。debug/配下はエンジン、それ以外はアプリのルート。
    std::string newFilePath = AssetPath::Image(filePath);

    // 読み込み済みテクスチャを検索
    if (textureDatas_.contains(newFilePath))
    {
        return;
    }

    // 描画テクスチャはファイルを読まず、名前の置き場所だけ用意する
    if (IsRenderTexturePath(filePath))
    {
        EnsureRenderTextureSlot(newFilePath);
        return;
    }

    // 前に読めなかった画像は読み直さない（描画のたびに呼ばれてもファイルを開きに行かないように）。
    // 置き直したら ReloadTexture で読み直せる
    if (missingTextures_.contains(newFilePath))
    {
        return;
    }

    // テクスチャ枚数上限をチェック
    assert(pSrvManager_->CanAllocate());

    DirectX::ScratchImage image{};
    if (!LoadImageFile(filePath, image))
    {
        // 参照された時に代わりを返せるよう、代わりのテクスチャは必ず読んでおく
        missingTextures_.insert(newFilePath);
        if (filePath != kFallbackTexture)
        {
            LoadTexture(kFallbackTexture);
        }
        return;
    }

    // テクスチャデータを追加して書き込む
    TextureData &textureData = textureDatas_[newFilePath];

    textureData.metadata = image.GetMetadata();
    textureData.resource = pDxCommon_->CreateTextureResource(textureData.metadata);
    textureData.intermediateResource = pDxCommon_->UploadTextureData(textureData.resource, image);

    textureData.srvIndex = pSrvManager_->Allocate() + kSRVIndexTop;
    textureData.srvHandleCPU = pSrvManager_->GetCPUDescriptorHandle(textureData.srvIndex);
    textureData.srvHandleGPU = pSrvManager_->GetGPUDescriptorHandle(textureData.srvIndex);

    pSrvManager_->CreateSRVforTexture2D(textureData.srvIndex, textureData.resource.Get(), textureData.metadata, UINT(textureData.metadata.mipLevels));
    ImGuiNotification::Post("テクスチャを読み込みました: " + filePath, {0.2f, 0.8f, 0.8f, 1.0f});
}

void TextureManager::ReloadTexture(const std::string &filePath)
{
    if (IsRenderTexturePath(filePath))
    {
        return;
    }
    const std::string fullPath = AssetPath::Image(filePath);
    // 前に読めなかった画像も、置き直されたかもしれないので読み直させる
    missingTextures_.erase(fullPath);

    auto it = textureDatas_.find(fullPath);
    if (it == textureDatas_.end())
    {
        // まだ読み込んでいないなら普通に読む
        LoadTexture(filePath);
        return;
    }

    DirectX::ScratchImage image{};
    if (!LoadImageFile(filePath, image))
    {
        return; // 読めなければ今のテクスチャを残しておく
    }

    TextureData &textureData = it->second;
    RetireResources(textureData);

    // SRVインデックスは据え置きのまま中身だけ差し替えるので、参照している側は何もしなくてよい
    textureData.metadata = image.GetMetadata();
    textureData.resource = pDxCommon_->CreateTextureResource(textureData.metadata);
    textureData.intermediateResource = pDxCommon_->UploadTextureData(textureData.resource, image);

    pSrvManager_->CreateSRVforTexture2D(textureData.srvIndex, textureData.resource.Get(), textureData.metadata, UINT(textureData.metadata.mipLevels));
}

D3D12_GPU_DESCRIPTOR_HANDLE TextureManager::UpdateDynamicTexture(const std::string &key, const uint8_t *rgba, int width, int height)
{
    if (rgba == nullptr || width <= 0 || height <= 0)
    {
        return D3D12_GPU_DESCRIPTOR_HANDLE{};
    }

    // キー初出時のみSRVインデックスを確保する（以降は同じインデックスへ書き直す）
    auto it = dynamicTextures_.find(key);
    if (it == dynamicTextures_.end())
    {
        assert(pSrvManager_->CanAllocate());
        TextureData fresh{};
        fresh.srvIndex = pSrvManager_->Allocate() + kSRVIndexTop;
        fresh.srvHandleCPU = pSrvManager_->GetCPUDescriptorHandle(fresh.srvIndex);
        fresh.srvHandleGPU = pSrvManager_->GetGPUDescriptorHandle(fresh.srvIndex);
        it = dynamicTextures_.emplace(key, std::move(fresh)).first;
    }
    TextureData &data = it->second;

    RetireResources(data);

    // メタデータを手動で組み立てる。スプライトはWIC FORCE_SRGBで読み込まれるため、
    // 見た目を一致させる目的でプレビューもSRGBとして扱う。
    DirectX::TexMetadata metadata{};
    metadata.width = static_cast<size_t>(width);
    metadata.height = static_cast<size_t>(height);
    metadata.depth = 1;
    metadata.arraySize = 1;
    metadata.mipLevels = 1;
    metadata.format = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;
    metadata.dimension = DirectX::TEX_DIMENSION_TEXTURE2D;

    DirectX::ScratchImage scratchImage{};
    HRESULT hr = scratchImage.Initialize2D(metadata.format, metadata.width, metadata.height, 1, 1);
    assert(SUCCEEDED(hr));

    const DirectX::Image *img = scratchImage.GetImages();
    for (int y = 0; y < height; ++y)
    {
        std::memcpy(
            img->pixels + y * img->rowPitch,
            rgba + static_cast<size_t>(y) * width * 4,
            static_cast<size_t>(width) * 4);
    }

    data.metadata = metadata;
    data.resource = pDxCommon_->CreateTextureResource(metadata);
    data.intermediateResource = pDxCommon_->UploadTextureData(data.resource, scratchImage);
    pSrvManager_->CreateSRVforTexture2D(data.srvIndex, data.resource.Get(), metadata, 1);

    return data.srvHandleGPU;
}

void TextureManager::LoadFontTexture(const std::string &fontFilePath, float fontSize, int atlasWidth, int atlasHeight)
{
    // フォントキーで重複ロードを防ぐ
    const std::string fontKey = MakeFontKey(fontFilePath, fontSize);
    if (fontDatas_.contains(fontKey))
    {
        return;
    }

    assert(pSrvManager_->CanAllocate());

    // TTFファイルをバイナリとして丸ごと読み込む
    const std::string fullPath = AssetPath::Font(fontFilePath);
    std::ifstream file(fullPath, std::ios::binary | std::ios::ate);
    if (!file.is_open())
    {
        // フォントが無くても止めない（文字が出ないだけ。GetFontData は nullptr を返す）
        AssetReport::Failed("フォント", fullPath);
        return;
    }
    const std::streamsize fileSize = file.tellg();
    file.seekg(0, std::ios::beg);
    std::vector<uint8_t> ttfBuffer(static_cast<size_t>(fileSize));
    file.read(reinterpret_cast<char *>(ttfBuffer.data()), fileSize);

    // stb_truetypeでグレースケールのグリフアトラスをベイクする
    // ベイク対象: ASCII 32('space') 〜 127 の96文字
    FontData fontData{};

    constexpr int kFirstChar = 32; // ' '(スペース)
    constexpr int kCharCount = 96; // ASCII 127まで
    constexpr int kMaxAtlasSide = 4096; // これ以上は広げない

    // 同じフォントサイズでも、字面の大きさはフォントごとに違う。
    // 固定のアトラスに焼こうとすると「このフォントなら何ピクセルまで入るか」を
    // 一つずつ手で探すことになるので、入らなければ倍に広げて焼き直す。
    // こうしておけば、どのフォントにも同じフォントサイズを渡せる
    std::vector<uint8_t> grayscaleBitmap;
    int bakedWidth = atlasWidth;
    int bakedHeight = atlasHeight;
    int bakeResult = 0;
    while (true)
    {
        grayscaleBitmap.assign(static_cast<size_t>(bakedWidth) * static_cast<size_t>(bakedHeight), 0);
        bakeResult = stbtt_BakeFontBitmap(
            ttfBuffer.data(), 0,
            fontSize,
            grayscaleBitmap.data(), bakedWidth, bakedHeight,
            kFirstChar, kCharCount,
            fontData.charData.data());

        if (bakeResult > 0)
        {
            break;
        }

        if (bakedWidth >= kMaxAtlasSide || bakedHeight >= kMaxAtlasSide)
        {
            Logger::Error("Failed to bake font atlas: \"" + fontFilePath +
                          "\". Font size " + std::to_string(static_cast<int>(fontSize)) +
                          " does not fit even in " + std::to_string(kMaxAtlasSide) + "x" +
                          std::to_string(kMaxAtlasSide) + ".");
            assert(bakeResult > 0);
            return;
        }

        bakedWidth *= 2;
        bakedHeight *= 2;
        Logger::Info("Font atlas enlarged to " + std::to_string(bakedWidth) + "x" +
                     std::to_string(bakedHeight) + " for \"" + fontFilePath +
                     "\" (size " + std::to_string(static_cast<int>(fontSize)) + ").");
    }

    atlasWidth = bakedWidth;
    atlasHeight = bakedHeight;
    fontData.atlasWidth = atlasWidth;
    fontData.atlasHeight = atlasHeight;

    // アトラスのグレースケールピクセルをCPU側でも保持する（テキストテクスチャ合成用）
    fontData.atlasPixels = grayscaleBitmap;

    // グレースケール(R8)をRGBA(R8G8B8A8)に展開する
    // RGB=白(255)固定、A=グリフのカバレッジ とすることでシェーダー側でαテストが容易になる
    DirectX::ScratchImage scratchImage{};
    HRESULT hr = scratchImage.Initialize2D(
        DXGI_FORMAT_R8G8B8A8_UNORM,
        static_cast<size_t>(atlasWidth),
        static_cast<size_t>(atlasHeight),
        1, 1);
    assert(SUCCEEDED(hr));

    const DirectX::Image *img = scratchImage.GetImages();
    uint8_t *dest = img->pixels;
    const size_t rowPitch = img->rowPitch; // D3D12のアライメントを考慮したピッチ

    for (int y = 0; y < atlasHeight; ++y)
    {
        for (int x = 0; x < atlasWidth; ++x)
        {
            const uint8_t alpha = grayscaleBitmap[y * atlasWidth + x];
            uint8_t *pixel = dest + y * rowPitch + x * 4;
            pixel[0] = 255;   // R
            pixel[1] = 255;   // G
            pixel[2] = 255;   // B
            pixel[3] = alpha; // A: グリフのカバレッジ
        }
    }

    // メタデータを手動で組み立ててGPUリソースを作成する
    DirectX::TexMetadata metadata{};
    metadata.width = static_cast<size_t>(atlasWidth);
    metadata.height = static_cast<size_t>(atlasHeight);
    metadata.depth = 1;
    metadata.arraySize = 1;
    metadata.mipLevels = 1;
    metadata.format = DXGI_FORMAT_R8G8B8A8_UNORM;
    metadata.dimension = DirectX::TEX_DIMENSION_TEXTURE2D;

    fontData.resource = pDxCommon_->CreateTextureResource(metadata);
    fontData.intermediateResource = pDxCommon_->UploadTextureData(fontData.resource, scratchImage);
    fontData.ttfBuffer = std::make_shared<std::vector<uint8_t>>(ttfBuffer);
    fontData.fontSize = fontSize;

    // SRVを割り当てて登録する
    fontData.srvIndex = pSrvManager_->Allocate() + kSRVIndexTop;
    fontData.srvHandleCPU = pSrvManager_->GetCPUDescriptorHandle(fontData.srvIndex);
    fontData.srvHandleGPU = pSrvManager_->GetGPUDescriptorHandle(fontData.srvIndex);

    pSrvManager_->CreateSRVforTexture2D(fontData.srvIndex, fontData.resource.Get(), metadata, 1);

    fontDatas_[fontKey] = std::move(fontData);
    ImGuiNotification::Post("フォントテクスチャを読み込みました: " + fontFilePath, {0.2f, 0.8f, 0.8f, 1.0f});
}

void TextureManager::Initialize(SrvManager *pSrvManager)
{
    pDxCommon_ = DirectXCommon::GetInstance();
    pSrvManager_ = pSrvManager;
    // SRVの数と同数
    textureDatas_.reserve(SrvManager::kMaxSRVCount);
}

void TextureManager::Finalize()
{
    // 通常テクスチャのSRVインデックスを解放する
    for (auto &pair : textureDatas_)
    {
        pSrvManager_->Free(pair.second.srvIndex - kSRVIndexTop);
    }
    textureDatas_.clear();

    // フォントアトラスのSRVインデックスを解放する
    for (auto &pair : fontDatas_)
    {
        pSrvManager_->Free(pair.second.srvIndex - kSRVIndexTop);
    }
    fontDatas_.clear();

    // 動的テクスチャのSRVインデックスを解放する
    for (auto &pair : dynamicTextures_)
    {
        pSrvManager_->Free(pair.second.srvIndex - kSRVIndexTop);
    }
    dynamicTextures_.clear();
    retiredResources_.clear();
}

uint32_t TextureManager::GetTextureIndexByFilePath(const std::string &filePath)
{
    // 相対パスから実パス(＝マップキー)を作る。
    return FindOrFallback(AssetPath::Image(filePath)).srvIndex;
}

D3D12_GPU_DESCRIPTOR_HANDLE TextureManager::GetSrvHandleGPU(const std::string &filePath)
{
    return FindOrFallback(filePath).srvHandleGPU;
}

const DirectX::TexMetadata &TextureManager::GetMetaData(const std::string &filePath)
{
    return FindOrFallback(AssetPath::Image(filePath)).metadata;
}

const TextureManager::TextureData &TextureManager::FindOrFallback(const std::string &fullPath)
{
    auto it = textureDatas_.find(fullPath);
    if (it != textureDatas_.end())
    {
        return it->second;
    }

    // 読めなかった画像は LoadTexture の時点で知らせてある。
    // それ以外は LoadTexture を呼ばずに使おうとしている（パスの書き間違いなど）ので、ここで知らせる
    if (!missingTextures_.contains(fullPath))
    {
        AssetReport::Failed("テクスチャ", fullPath, "LoadTexture() で読み込まれていません (パスの書き間違いの可能性があります)");
    }

    const std::string fallbackPath = AssetPath::Image(kFallbackTexture);
    if (!textureDatas_.contains(fallbackPath))
    {
        LoadTexture(kFallbackTexture);
    }
    // 代わりのテクスチャはエンジン同梱。これすら無いならエンジンのアセットが壊れているので、ここは止める
    auto fallback = textureDatas_.find(fallbackPath);
    assert(fallback != textureDatas_.end() && "代わりのテクスチャ (debug/white1x1.png) がありません");
    return fallback->second;
}

bool TextureManager::IsRenderTexturePath(const std::string &filePath)
{
    return filePath.starts_with(kRenderTexturePrefix);
}

void TextureManager::WriteFallbackSrv(TextureData &data)
{
    const std::string fallbackPath = AssetPath::Image(kFallbackTexture);
    if (!textureDatas_.contains(fallbackPath))
    {
        LoadTexture(kFallbackTexture);
    }
    const TextureData &fallback = textureDatas_.at(fallbackPath);
    data.metadata = fallback.metadata;
    data.resource = fallback.resource;
    pSrvManager_->CreateSRVforTexture2D(data.srvIndex, fallback.resource.Get(), fallback.metadata,
                                        static_cast<UINT>(fallback.metadata.mipLevels));
}

TextureManager::TextureData &TextureManager::EnsureRenderTextureSlot(const std::string &fullPath)
{
    auto it = textureDatas_.find(fullPath);
    if (it != textureDatas_.end())
    {
        return it->second;
    }
    TextureData data{};
    data.srvIndex = pSrvManager_->Allocate() + kSRVIndexTop;
    data.srvHandleCPU = pSrvManager_->GetCPUDescriptorHandle(data.srvIndex);
    data.srvHandleGPU = pSrvManager_->GetGPUDescriptorHandle(data.srvIndex);
    WriteFallbackSrv(data);
    return textureDatas_.emplace(fullPath, std::move(data)).first->second;
}

void TextureManager::BindRenderTexture(const std::string &filePath, ID3D12Resource *pResource, uint32_t width, uint32_t height)
{
    TextureData &data = EnsureRenderTextureSlot(AssetPath::Image(filePath));
    data.resource = pResource;
    data.metadata = DirectX::TexMetadata{};
    data.metadata.width = width;
    data.metadata.height = height;
    data.metadata.depth = 1;
    data.metadata.arraySize = 1;
    data.metadata.mipLevels = 1;
    data.metadata.format = kSceneColorFormat;
    data.metadata.dimension = DirectX::TEX_DIMENSION_TEXTURE2D;
    pSrvManager_->CreateSRVforRenderTexture(data.srvIndex, pResource);
}

void TextureManager::UnbindRenderTexture(const std::string &filePath)
{
    auto it = textureDatas_.find(AssetPath::Image(filePath));
    if (it == textureDatas_.end())
    {
        return;
    }
    WriteFallbackSrv(it->second);
}

ID3D12Resource *TextureManager::GetTextureResource(const std::string &filePath)
{
    const std::string fullPath = AssetPath::Image(filePath);
    auto it = textureDatas_.find(fullPath);
    if (it == textureDatas_.end())
    {
        return nullptr;
    }
    return it->second.resource.Get();
}

const TextureManager::FontData *TextureManager::GetFontData(const std::string &fontKey) const
{
    auto it = fontDatas_.find(fontKey);
    if (it != fontDatas_.end())
    {
        return &it->second;
    }
    return nullptr;
}

void TextureManager::ReloadFontTexture(const std::string &fontFilePath, float fontSize)
{
    // 前のフレームで投入したコマンドがまだアトラスを参照している可能性があるので、
    // GPU の完了を待ってから解放する
    DirectXCommon::GetInstance()->WaitForGPU();

    // 同じフォントの読み込み済みぶんを外す（キーは "<ファイル名>_<サイズ>"）
    const std::string prefix = fontFilePath + "_";
    for (auto it = fontDatas_.begin(); it != fontDatas_.end();)
    {
        if (it->first.compare(0, prefix.size(), prefix) == 0)
        {
            pSrvManager_->Free(it->second.srvIndex - kSRVIndexTop);
            it = fontDatas_.erase(it);
        }
        else
        {
            ++it;
        }
    }

    LoadFontTexture(fontFilePath, fontSize);
    Logger::Info("Font reloaded: \"" + fontFilePath + "\" at size " +
                 std::to_string(static_cast<int>(fontSize)) +
                 ". 既に作ってある文字画像は作り直しが必要です（Assets/images/Text）");
}

std::string TextureManager::FindFontKey(const std::string &fontFilePath) const
{
    // キーは "<ファイル名>_<サイズ>" の形。サイズは問わずに前方一致で探す
    const std::string prefix = fontFilePath + "_";
    for (const auto &[key, data] : fontDatas_)
    {
        if (key.compare(0, prefix.size(), prefix) == 0)
        {
            return key;
        }
    }
    return {};
}

std::string TextureManager::MakeFontKey(const std::string &fontFilePath, float fontSize)
{
    // フォントパスとサイズを組み合わせて一意なキーを生成する
    // floatをそのまま文字列化すると精度問題が出るためintに丸める
    return fontFilePath + "_" + std::to_string(static_cast<int>(fontSize));
}

std::vector<std::string> TextureManager::GetAllFontKeys() const
{
    std::vector<std::string> keys;
    keys.reserve(fontDatas_.size());
    for (const auto &pair : fontDatas_)
    {
        keys.push_back(pair.first);
    }
    return keys;
}

void TextureManager::LoadAllTextures()
{
    // images はエンジン(debug)とアプリの 2 ルートに分割されているため両方を走査する。
    // 相対パスは各ルート基点で作るので AssetPath::Image() が正しいルートへ振り分ける。
    for (const std::string &baseDir : AssetPath::ImageScanRoots())
    {

        // ディレクトリが存在しない場合はスキップ
        if (!std::filesystem::exists(baseDir))
        {
            continue;
        }

        // 再帰的探索
        for (auto &entry : std::filesystem::recursive_directory_iterator(baseDir))
        {

            // ファイルでなければスキップ
            if (!entry.is_regular_file())
                continue;

            // 拡張子を取得
            std::string ext = entry.path().extension().string();

            // png・jpg 以外は無視
            if (ext != ".png" && ext != ".jpg")
                continue;

            // baseDir からの相対パスを作成
            std::filesystem::path relative = entry.path().lexically_relative(baseDir);

            // Windows だとパス区切りが \ なので / に統一する
            std::string file = relative.string();
            std::replace(file.begin(), file.end(), '\\', '/');

            // 既にロード済みならスキップ
            if (textureDatas_.contains(AssetPath::Image(file)))
            {
                continue;
            }

            // テクスチャを読み込む
            LoadTexture(file);
        }
    }
}
} // namespace Hagine
