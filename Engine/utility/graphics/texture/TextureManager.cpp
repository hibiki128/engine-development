// stb_truetype の実装
#define STB_TRUETYPE_IMPLEMENTATION
#include "TextureManager.h"
#include "DirectXCommon.h"
#include "TextureDiskCache.h"
#include <asset/AssetPath.h>
#include <asset/AssetReport.h>
#include "utility/debug/imgui/widget/ImGuiNotification.h"
#include <debug/log/Logger.h>
#include <parallel/ParallelFor.h>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <vector>

namespace Hagine {
namespace {

/// <summary>
/// バイト列のハッシュを算出（8バイト単位の FNV-1a、サイズも反映）
/// </summary>
uint64_t HashBytes(const std::vector<uint8_t> &bytes)
{
    constexpr uint64_t kPrime = 0x100000001b3ull;
    uint64_t hash = 0xcbf29ce484222325ull ^ static_cast<uint64_t>(bytes.size());
    const size_t wordCount = bytes.size() / sizeof(uint64_t);
    for (size_t i = 0; i < wordCount; ++i)
    {
        uint64_t word = 0;
        std::memcpy(&word, bytes.data() + i * sizeof(uint64_t), sizeof(uint64_t));
        hash = (hash ^ word) * kPrime;
    }
    for (size_t i = wordCount * sizeof(uint64_t); i < bytes.size(); ++i)
    {
        hash = (hash ^ bytes[i]) * kPrime;
    }
    return hash;
}

} // namespace

void TextureManager::ReadImageFile(ImageJob &job)
{
    // ファイルの中身を読み込み
    const std::filesystem::path path(std::u8string(job.fullPath.begin(), job.fullPath.end()));
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file.is_open())
    {
        job.failReason = "ファイルを開けません";
        return;
    }
    const std::streamsize size = file.tellg();
    if (size < 0)
    {
        job.failReason = "ファイルの大きさを取得できません";
        return;
    }
    file.seekg(0, std::ios::beg);
    job.bytes.resize(static_cast<size_t>(size));
    if (size > 0 && !file.read(reinterpret_cast<char *>(job.bytes.data()), size))
    {
        job.failReason = "ファイルを読み込めません";
        return;
    }

    job.contentHash = HashBytes(job.bytes);
    job.isDDS = job.fullPath.ends_with(".dds");
    job.read = true;
}

void TextureManager::DecodeImage(ImageJob &job)
{
    // 前回の展開結果を使用（圧縮対象は BC7 → 展開のみ の順）
    const bool compressionTarget = !job.isDDS && TextureDiskCache::IsCompressionTarget(job.filePath);
    if (!job.isDDS)
    {
        const uint64_t size = job.bytes.size();
        if (compressionTarget && TextureDiskCache::Load(job.contentHash, size, TextureDiskCache::Variant::Compressed, job.image))
        {
            job.fromCache = true;
            job.decoded = true;
            return;
        }
        if (TextureDiskCache::Load(job.contentHash, size, TextureDiskCache::Variant::Raw, job.image))
        {
            // 圧縮できる画像は圧縮を依頼
            job.fromCache = true;
            job.decoded = true;
            job.needsCompression = compressionTarget && TextureDiskCache::CanCompress(job.image.GetMetadata());
            return;
        }
    }

    // 画像を展開してミップマップを作成
    const HRESULT hr = TextureDiskCache::Decode(job.bytes.data(), job.bytes.size(), job.isDDS, job.image);
    if (FAILED(hr))
    {
        char hrText[16] = {};
        snprintf(hrText, sizeof(hrText), "0x%08X", static_cast<unsigned int>(hr));
        job.failReason = std::string("対応していない形式か、壊れている可能性があります (HRESULT=") + hrText + ")";
        return;
    }
    job.decoded = true;

    // 展開結果を保存（BC7 にできる画像は別スレッドで圧縮）
    if (!job.isDDS)
    {
        if (compressionTarget && TextureDiskCache::CanCompress(job.image.GetMetadata()))
        {
            job.needsCompression = true;
        }
        else
        {
            TextureDiskCache::Save(job.contentHash, job.bytes.size(), TextureDiskCache::Variant::Raw, job.image);
        }
    }
}

void TextureManager::QueueCompression(ImageJob &job)
{
    if (!job.needsCompression || job.bytes.empty())
    {
        return;
    }
    if (!compressor_)
    {
        compressor_ = std::make_unique<TextureDiskCache::Compressor>();
    }
    compressor_->Enqueue(job.contentHash, std::move(job.bytes));
    job.needsCompression = false;
}

const TextureManager::TextureData *TextureManager::FindSameContent(uint64_t contentHash) const
{
    auto owner = contentOwners_.find(contentHash);
    if (owner == contentOwners_.end())
    {
        return nullptr;
    }
    auto it = textureDatas_.find(owner->second);
    return (it == textureDatas_.end() || !it->second.resource) ? nullptr : &it->second;
}

void TextureManager::RegisterImage(ImageJob &job, BatchLoadResult &result)
{
    const TextureData *same = job.read ? FindSameContent(job.contentHash) : nullptr;

    // 読み込み失敗の通知
    if (!same && !job.decoded)
    {
        AssetReport::Failed("テクスチャ", job.fullPath, job.failReason, AssetReport::SuggestOtherRoot("images", job.filePath));
        missingTextures_.insert(job.fullPath);
        ++result.failed;

        // 参照時に返す代わりのテクスチャを読み込み
        if (job.filePath != kFallbackTexture)
        {
            LoadTexture(kFallbackTexture);
        }
        return;
    }

    // テクスチャ枚数上限をチェック
    assert(pSrvManager_->CanAllocate());

    TextureData textureData{};
    isDDS_ = job.isDDS;
    if (same)
    {
        // 中身が同じテクスチャのリソースを共有
        textureData.metadata = same->metadata;
        textureData.resource = same->resource;
        ++result.shared;
    }
    else
    {
        // GPU へ転送（転送元は GPU の転送完了後に解放）
        textureData.metadata = job.image.GetMetadata();
        textureData.resource = pDxCommon_->CreateTextureResource(textureData.metadata);
        pDxCommon_->ReleaseLater(pDxCommon_->UploadTextureData(textureData.resource, job.image));
        contentOwners_.try_emplace(job.contentHash, job.fullPath);
        ++result.loaded;
        if (job.fromCache)
        {
            ++result.cached;
        }
    }

    // SRV を作成
    textureData.srvIndex = pSrvManager_->Allocate();
    textureData.srvHandleCPU = pSrvManager_->GetCPUDescriptorHandle(textureData.srvIndex);
    textureData.srvHandleGPU = pSrvManager_->GetGPUDescriptorHandle(textureData.srvIndex);
    pSrvManager_->CreateSRVforTexture2D(textureData.srvIndex, textureData.resource.Get(), textureData.metadata,
                                        UINT(textureData.metadata.mipLevels));

    textureDatas_.emplace(job.fullPath, std::move(textureData));
    ImGuiNotification::Post("テクスチャを読み込みました: " + job.filePath, {0.2f, 0.8f, 0.8f, 1.0f});
}

void TextureManager::RetireResources(TextureData &data)
{
    // 差し替えたフレーム番号と一緒に退避
    if (data.resource)
    {
        retiredResources_.push_back({data.resource, frameCounter_});
    }
}

void TextureManager::EndFrame()
{
    ++frameCounter_;

    // 退避から kRetireFrames 経過したリソースを解放
    std::erase_if(retiredResources_, [this](const RetiredResource &retired) {
        return retired.frame + kRetireFrames <= frameCounter_;
    });
}

void TextureManager::LoadTexture(const std::string &filePath)
{
    // 読み込み済み・読み込めなかった画像は対象外
    const std::string fullPath = AssetPath::Image(filePath);
    if (textureDatas_.contains(fullPath) || missingTextures_.contains(fullPath))
    {
        return;
    }
    LoadTextures({filePath});
}

TextureManager::BatchLoadResult TextureManager::LoadTextures(const std::vector<std::string> &filePaths)
{
    BatchLoadResult result;

    // 読み込む画像の一覧を作成（読み込み済み・読み込めなかった画像・重複は除外）
    std::vector<ImageJob> jobs;
    std::unordered_set<std::string> queuedPaths;
    for (const std::string &filePath : filePaths)
    {
        const std::string fullPath = AssetPath::Image(filePath);
        if (textureDatas_.contains(fullPath) || missingTextures_.contains(fullPath) || queuedPaths.contains(fullPath))
        {
            continue;
        }

        // 描画テクスチャは名前の置き場所だけ用意
        if (IsRenderTexturePath(filePath))
        {
            EnsureRenderTextureSlot(fullPath);
            continue;
        }

        queuedPaths.insert(fullPath);
        ImageJob job;
        job.filePath = filePath;
        job.fullPath = fullPath;
        jobs.push_back(std::move(job));
    }
    if (jobs.empty())
    {
        return result;
    }

    // 経過時間をミリ秒で加算
    using Clock = std::chrono::steady_clock;
    auto addElapsed = [](double &total, Clock::time_point begin) {
        total += std::chrono::duration<double, std::milli>(Clock::now() - begin).count();
    };

    // ファイルの中身を並列で読み込み
    Clock::time_point stepStart = Clock::now();
    ParallelFor(jobs.size(), [&jobs](size_t index) { ReadImageFile(jobs[index]); });
    addElapsed(result.readMilliseconds, stepStart);

    // 一覧内で中身が同じ画像を検出
    std::unordered_map<uint64_t, int> firstJobByHash;
    for (size_t i = 0; i < jobs.size(); ++i)
    {
        if (!jobs[i].read)
        {
            continue;
        }
        auto [it, inserted] = firstJobByHash.try_emplace(jobs[i].contentHash, static_cast<int>(i));
        if (!inserted)
        {
            jobs[i].sameContentAs = it->second;
        }
    }

    for (size_t chunkBegin = 0; chunkBegin < jobs.size(); chunkBegin += kDecodeChunkSize)
    {
        const size_t chunkEnd = (std::min)(chunkBegin + kDecodeChunkSize, jobs.size());

        // 中身が同じ画像を除いて並列で展開
        std::vector<size_t> decodeIndices;
        for (size_t i = chunkBegin; i < chunkEnd; ++i)
        {
            if (jobs[i].read && jobs[i].sameContentAs < 0 && !FindSameContent(jobs[i].contentHash))
            {
                decodeIndices.push_back(i);
            }
        }
        stepStart = Clock::now();
        ParallelFor(decodeIndices.size(), [&jobs, &decodeIndices](size_t index) { DecodeImage(jobs[decodeIndices[index]]); });
        addElapsed(result.decodeMilliseconds, stepStart);

        // 一覧の順に登録し、展開済みの画像を解放
        stepStart = Clock::now();
        for (size_t i = chunkBegin; i < chunkEnd; ++i)
        {
            ImageJob &job = jobs[i];
            if (job.sameContentAs >= 0 && !job.decoded)
            {
                job.failReason = jobs[job.sameContentAs].failReason;
            }
            RegisterImage(job, result);
            QueueCompression(job);
            job.image.Release();
            std::vector<uint8_t>().swap(job.bytes);
        }
        addElapsed(result.uploadMilliseconds, stepStart);
    }
    return result;
}

void TextureManager::ReloadTexture(const std::string &filePath)
{
    if (IsRenderTexturePath(filePath))
    {
        return;
    }

    // 読み込めなかった画像も読み直しの対象
    const std::string fullPath = AssetPath::Image(filePath);
    missingTextures_.erase(fullPath);

    // 未読み込みなら通常の読み込み
    auto it = textureDatas_.find(fullPath);
    if (it == textureDatas_.end())
    {
        LoadTexture(filePath);
        return;
    }

    ImageJob job;
    job.filePath = filePath;
    job.fullPath = fullPath;
    ReadImageFile(job);
    if (job.read)
    {
        DecodeImage(job);
    }
    if (!job.decoded)
    {
        // 読み込めなければ今のテクスチャを維持
        AssetReport::Failed("テクスチャ", fullPath, job.failReason, AssetReport::SuggestOtherRoot("images", filePath));
        return;
    }

    TextureData &textureData = it->second;
    RetireResources(textureData);

    // 古い中身の共有元の登録を解除
    std::erase_if(contentOwners_, [&fullPath](const auto &owner) { return owner.second == fullPath; });

    // SRVインデックスは据え置きで中身だけ差し替え
    isDDS_ = job.isDDS;
    textureData.metadata = job.image.GetMetadata();
    textureData.resource = pDxCommon_->CreateTextureResource(textureData.metadata);
    pDxCommon_->ReleaseLater(pDxCommon_->UploadTextureData(textureData.resource, job.image));
    contentOwners_.try_emplace(job.contentHash, fullPath);

    pSrvManager_->CreateSRVforTexture2D(textureData.srvIndex, textureData.resource.Get(), textureData.metadata, UINT(textureData.metadata.mipLevels));
    QueueCompression(job);
}

D3D12_GPU_DESCRIPTOR_HANDLE TextureManager::UpdateDynamicTexture(const std::string &key, const uint8_t *rgba, int width, int height)
{
    if (rgba == nullptr || width <= 0 || height <= 0)
    {
        return D3D12_GPU_DESCRIPTOR_HANDLE{};
    }

    // キーの初回のみSRVインデックスを確保
    auto it = dynamicTextures_.find(key);
    if (it == dynamicTextures_.end())
    {
        assert(pSrvManager_->CanAllocate());
        TextureData fresh{};
        fresh.srvIndex = pSrvManager_->Allocate();
        fresh.srvHandleCPU = pSrvManager_->GetCPUDescriptorHandle(fresh.srvIndex);
        fresh.srvHandleGPU = pSrvManager_->GetGPUDescriptorHandle(fresh.srvIndex);
        it = dynamicTextures_.emplace(key, std::move(fresh)).first;
    }
    TextureData &data = it->second;

    RetireResources(data);

    // メタデータを作成（スプライトに合わせて SRGB）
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

    // ピクセル列を行ごとにコピー
    const DirectX::Image *img = scratchImage.GetImages();
    for (int y = 0; y < height; ++y)
    {
        std::memcpy(
            img->pixels + y * img->rowPitch,
            rgba + static_cast<size_t>(y) * width * 4,
            static_cast<size_t>(width) * 4);
    }

    // GPU へ転送（転送元は GPU の転送完了後に解放）
    data.metadata = metadata;
    data.resource = pDxCommon_->CreateTextureResource(metadata);
    pDxCommon_->ReleaseLater(pDxCommon_->UploadTextureData(data.resource, scratchImage));
    pSrvManager_->CreateSRVforTexture2D(data.srvIndex, data.resource.Get(), metadata, 1);

    return data.srvHandleGPU;
}

void TextureManager::LoadFontTexture(const std::string &fontFilePath, float fontSize, int atlasWidth, int atlasHeight)
{
    // 読み込み済みのフォントは対象外
    const std::string fontKey = MakeFontKey(fontFilePath, fontSize);
    if (fontDatas_.contains(fontKey))
    {
        return;
    }

    assert(pSrvManager_->CanAllocate());

    // フォントファイルを読み込み（無ければ文字なしで続行）
    const std::string fullPath = AssetPath::Font(fontFilePath);
    std::ifstream file(fullPath, std::ios::binary | std::ios::ate);
    if (!file.is_open())
    {
        AssetReport::Failed("フォント", fullPath);
        return;
    }
    const std::streamsize fileSize = file.tellg();
    file.seekg(0, std::ios::beg);
    std::vector<uint8_t> ttfBuffer(static_cast<size_t>(fileSize));
    file.read(reinterpret_cast<char *>(ttfBuffer.data()), fileSize);

    FontData fontData{};

    constexpr int kFirstChar = 32;      // ベイクする最初の文字（スペース）
    constexpr int kCharCount = 96;      // ベイクする文字数（ASCII 127 まで）
    constexpr int kMaxAtlasSide = 4096; // アトラスの1辺の上限

    // 文字の大きさからアトラスの1辺を見積もり（全グリフの面積の目安を2の累乗へ切り上げ）
    const float estimatedArea = static_cast<float>(kCharCount) * fontSize * fontSize * 0.5f;
    int estimatedSide = 1;
    while (estimatedSide < kMaxAtlasSide && static_cast<float>(estimatedSide) * static_cast<float>(estimatedSide) < estimatedArea)
    {
        estimatedSide *= 2;
    }

    // グリフアトラスをベイク（入りきらなければ倍に拡大して再ベイク）
    std::vector<uint8_t> grayscaleBitmap;
    int bakedWidth = (std::max)(atlasWidth, estimatedSide);
    int bakedHeight = (std::max)(atlasHeight, estimatedSide);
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

    // 文字画像の合成用にグレースケールアトラスを保持
    fontData.atlasPixels = std::move(grayscaleBitmap);

    // グレースケールを RGBA に展開（RGB は白、A はグリフの被覆率）
    DirectX::ScratchImage scratchImage{};
    HRESULT hr = scratchImage.Initialize2D(
        DXGI_FORMAT_R8G8B8A8_UNORM,
        static_cast<size_t>(atlasWidth),
        static_cast<size_t>(atlasHeight),
        1, 1);
    assert(SUCCEEDED(hr));

    const DirectX::Image *img = scratchImage.GetImages();
    uint8_t *dest = img->pixels;
    const size_t rowPitch = img->rowPitch;

    for (int y = 0; y < atlasHeight; ++y)
    {
        for (int x = 0; x < atlasWidth; ++x)
        {
            const uint8_t alpha = fontData.atlasPixels[y * atlasWidth + x];
            uint8_t *pixel = dest + y * rowPitch + x * 4;
            pixel[0] = 255;
            pixel[1] = 255;
            pixel[2] = 255;
            pixel[3] = alpha;
        }
    }

    // GPU リソースを作成して転送（転送元は GPU の転送完了後に解放）
    DirectX::TexMetadata metadata{};
    metadata.width = static_cast<size_t>(atlasWidth);
    metadata.height = static_cast<size_t>(atlasHeight);
    metadata.depth = 1;
    metadata.arraySize = 1;
    metadata.mipLevels = 1;
    metadata.format = DXGI_FORMAT_R8G8B8A8_UNORM;
    metadata.dimension = DirectX::TEX_DIMENSION_TEXTURE2D;

    fontData.resource = pDxCommon_->CreateTextureResource(metadata);
    pDxCommon_->ReleaseLater(pDxCommon_->UploadTextureData(fontData.resource, scratchImage));
    fontData.ttfBuffer = std::make_shared<std::vector<uint8_t>>(std::move(ttfBuffer));
    fontData.fontSize = fontSize;

    // SRV を作成して登録
    fontData.srvIndex = pSrvManager_->Allocate();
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
    textureDatas_.reserve(SrvManager::kMaxSRVCount);
}

TextureManager::TextureManager() = default;
TextureManager::~TextureManager() = default;

void TextureManager::Finalize()
{
    // 圧縮スレッドを停止
    if (compressor_)
    {
        compressor_->Stop();
        compressor_.reset();
    }

    // 通常テクスチャのSRVインデックスを解放
    for (auto &pair : textureDatas_)
    {
        pSrvManager_->Free(pair.second.srvIndex);
    }
    textureDatas_.clear();
    contentOwners_.clear();

    // フォントアトラスのSRVインデックスを解放
    for (auto &pair : fontDatas_)
    {
        pSrvManager_->Free(pair.second.srvIndex);
    }
    fontDatas_.clear();

    // 動的テクスチャのSRVインデックスを解放
    for (auto &pair : dynamicTextures_)
    {
        pSrvManager_->Free(pair.second.srvIndex);
    }
    dynamicTextures_.clear();
    retiredResources_.clear();
}

uint32_t TextureManager::GetTextureIndexByFilePath(const std::string &filePath)
{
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

    // LoadTexture を通っていないパスを通知（読み込めなかった画像は通知済み）
    if (!missingTextures_.contains(fullPath))
    {
        AssetReport::Failed("テクスチャ", fullPath, "LoadTexture() で読み込まれていません (パスの書き間違いの可能性があります)");
    }

    const std::string fallbackPath = AssetPath::Image(kFallbackTexture);
    if (!textureDatas_.contains(fallbackPath))
    {
        LoadTexture(kFallbackTexture);
    }
    // 代わりのテクスチャ（エンジン同梱）が無ければ停止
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
    data.srvIndex = pSrvManager_->Allocate();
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
    // GPU の完了を待機してからアトラスを解放
    DirectXCommon::GetInstance()->WaitForGPU();

    // 同じフォントの読み込み済み分を削除（キーは "<ファイル名>_<サイズ>"）
    const std::string prefix = fontFilePath + "_";
    for (auto it = fontDatas_.begin(); it != fontDatas_.end();)
    {
        if (it->first.compare(0, prefix.size(), prefix) == 0)
        {
            pSrvManager_->Free(it->second.srvIndex);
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
    // サイズを問わず前方一致で検索（キーは "<ファイル名>_<サイズ>"）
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
    // サイズは整数に丸めてキーに使用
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
    using Clock = std::chrono::steady_clock;
    const Clock::time_point startTime = Clock::now();

    // エンジン側(debug)とアプリ側の両ルートを走査
    std::vector<std::string> filePaths;
    for (const std::string &baseDir : AssetPath::ImageScanRoots())
    {
        if (!std::filesystem::exists(baseDir))
        {
            continue;
        }

        for (auto &entry : std::filesystem::recursive_directory_iterator(baseDir))
        {
            if (!entry.is_regular_file())
            {
                continue;
            }

            // png・jpg だけ
            std::string ext = entry.path().extension().string();
            if (ext != ".png" && ext != ".jpg")
            {
                continue;
            }

            // ルートからの相対パス（区切りは "/"）
            std::filesystem::path relative = entry.path().lexically_relative(baseDir);
            std::string file = relative.string();
            std::replace(file.begin(), file.end(), '\\', '/');
            filePaths.push_back(file);
        }
    }

    const BatchLoadResult result = LoadTextures(filePaths);

    // 読み込み時間を記録
    const long long elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - startTime).count();
    Logger::Info(std::format("[TextureManager] 画像の読み込み時間 {} ms（ファイル {:.0f} ms / 展開 {:.0f} ms / GPU 登録 {:.0f} ms: 新規 {} 枚（うちキャッシュ {} 枚）・中身が同じで共有 {} 枚・失敗 {} 枚）",
                             elapsed, result.readMilliseconds, result.decodeMilliseconds, result.uploadMilliseconds,
                             result.loaded, result.cached, result.shared, result.failed));
}
} // namespace Hagine
