#include "TextureDiskCache.h"
#include <asset/AssetCache.h>
#include <debug/log/Logger.h>
#include <chrono>
#include <d3d11.h>
#include <format>

#pragma comment(lib, "d3d11.lib")

namespace DirectX {
// GPU（D3D11）での圧縮の宣言
HRESULT __cdecl Compress(ID3D11Device *pDevice, const Image *srcImages, size_t nimages, const TexMetadata &metadata,
                         DXGI_FORMAT format, TEX_COMPRESS_FLAGS compress, float alphaWeight, ScratchImage &cImages) noexcept;
} // namespace DirectX

namespace Hagine {
namespace TextureDiskCache {
namespace {

constexpr uint32_t kMipLevels = 4; // 作成するミップマップの段数

/// <summary>
/// キャッシュファイルのパスを取得
/// </summary>
std::filesystem::path CachePath(uint64_t contentHash, uint64_t sourceSize, Variant variant)
{
    // 版の名前（展開・圧縮の設定の変更時に更新）
    const char *variantName = variant == Variant::Compressed ? "bc7v1" : "raw1";
    return AssetCache::Root() / "textures" / std::format("{:016x}_{:x}_{}.dds", contentHash, sourceSize, variantName);
}

} // namespace

HRESULT Decode(const uint8_t *bytes, size_t size, bool isDDS, DirectX::ScratchImage &outImage)
{
    // 画像を展開
    DirectX::ScratchImage image{};
    const HRESULT hr = isDDS
                           ? DirectX::LoadFromDDSMemory(bytes, size, DirectX::DDS_FLAGS_NONE, nullptr, image)
                           : DirectX::LoadFromWICMemory(bytes, size, DirectX::WIC_FLAGS_FORCE_SRGB, nullptr, image);
    if (FAILED(hr))
    {
        return hr;
    }

    // 圧縮フォーマットはそのまま、それ以外はミップマップを作成
    if (DirectX::IsCompressed(image.GetMetadata().format))
    {
        outImage = std::move(image);
        return S_OK;
    }
    DirectX::ScratchImage mipImages{};
    const HRESULT mipResult = DirectX::GenerateMipMaps(image.GetImages(), image.GetImageCount(), image.GetMetadata(),
                                                       DirectX::TEX_FILTER_SRGB, kMipLevels, mipImages);
    outImage = SUCCEEDED(mipResult) ? std::move(mipImages) : std::move(image);
    return S_OK;
}

bool IsCompressionTarget(const std::string &filePath)
{
    return filePath.starts_with("../models/");
}

bool CanCompress(const DirectX::TexMetadata &metadata)
{
    // 8bit の RGBA でブロック（4x4）に割り切れる 2D 画像
    bool rgba8 = false;
    switch (metadata.format)
    {
    case DXGI_FORMAT_R8G8B8A8_UNORM:
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8X8_UNORM:
    case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
        rgba8 = true;
        break;
    default:
        break;
    }
    return rgba8 && metadata.dimension == DirectX::TEX_DIMENSION_TEXTURE2D && metadata.arraySize == 1 && metadata.depth == 1 &&
           metadata.width % 4 == 0 && metadata.height % 4 == 0;
}

bool Load(uint64_t contentHash, uint64_t sourceSize, Variant variant, DirectX::ScratchImage &outImage)
{
    const std::filesystem::path path = CachePath(contentHash, sourceSize, variant);
    DirectX::ScratchImage image{};
    if (FAILED(DirectX::LoadFromDDSFile(path.c_str(), DirectX::DDS_FLAGS_NONE, nullptr, image)))
    {
        return false;
    }
    outImage = std::move(image);
    return true;
}

bool Save(uint64_t contentHash, uint64_t sourceSize, Variant variant, const DirectX::ScratchImage &image)
{
    DirectX::Blob blob;
    if (FAILED(DirectX::SaveToDDSMemory(image.GetImages(), image.GetImageCount(), image.GetMetadata(), DirectX::DDS_FLAGS_NONE, blob)))
    {
        return false;
    }
    return AssetCache::WriteFile(CachePath(contentHash, sourceSize, variant), blob.GetBufferPointer(), blob.GetBufferSize());
}

Compressor::~Compressor()
{
    Stop();
}

void Compressor::Enqueue(uint64_t contentHash, std::vector<uint8_t> &&bytes)
{
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopping_)
    {
        return;
    }
    requests_.push_back({contentHash, std::move(bytes)});
    if (!thread_.joinable())
    {
        thread_ = std::thread(&Compressor::Run, this);
    }
    condition_.notify_one();
}

void Compressor::Stop()
{
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stopping_ = true;
        requests_.clear();
    }
    condition_.notify_all();
    if (thread_.joinable())
    {
        thread_.join();
    }
}

void Compressor::Run()
{
    // WIC の利用準備と優先度の引き下げ
    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_LOWEST);

    // GPU 圧縮用の D3D11 デバイスを作成（失敗時は CPU で圧縮）
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    const D3D_FEATURE_LEVEL featureLevel = D3D_FEATURE_LEVEL_11_0;
    if (FAILED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, &featureLevel, 1, D3D11_SDK_VERSION,
                                 &device, nullptr, nullptr)))
    {
        device.Reset();
    }

    while (true)
    {
        // 依頼を取り出し
        Request request;
        {
            std::unique_lock<std::mutex> lock(mutex_);
            condition_.wait(lock, [this]() { return stopping_ || !requests_.empty(); });
            if (stopping_)
            {
                break;
            }
            request = std::move(requests_.front());
            requests_.pop_front();
        }

        // 圧縮済みの物は対象外
        std::error_code error;
        if (std::filesystem::exists(CachePath(request.contentHash, request.bytes.size(), Variant::Compressed), error))
        {
            continue;
        }

        // 展開して BC7 へ圧縮（sRGB の有無は元の形式に合わせる）
        const auto start = std::chrono::steady_clock::now();
        DirectX::ScratchImage image{};
        if (FAILED(Decode(request.bytes.data(), request.bytes.size(), false, image)) || !CanCompress(image.GetMetadata()))
        {
            continue;
        }
        const DXGI_FORMAT target = DirectX::IsSRGB(image.GetMetadata().format) ? DXGI_FORMAT_BC7_UNORM_SRGB : DXGI_FORMAT_BC7_UNORM;
        DirectX::ScratchImage compressed{};
        HRESULT hr = E_FAIL;
        bool usedGpu = false;
        if (device)
        {
            hr = DirectX::Compress(device.Get(), image.GetImages(), image.GetImageCount(), image.GetMetadata(), target,
                                   DirectX::TEX_COMPRESS_DEFAULT, 1.0f, compressed);
            usedGpu = SUCCEEDED(hr);
        }
        if (FAILED(hr))
        {
            hr = DirectX::Compress(image.GetImages(), image.GetImageCount(), image.GetMetadata(), target,
                                   DirectX::TEX_COMPRESS_BC7_QUICK, DirectX::TEX_THRESHOLD_DEFAULT, compressed);
        }
        if (FAILED(hr))
        {
            continue;
        }
        if (Save(request.contentHash, request.bytes.size(), Variant::Compressed, compressed))
        {
            // 展開のみの保存結果を削除
            std::filesystem::remove(CachePath(request.contentHash, request.bytes.size(), Variant::Raw), error);
        }

        const double milliseconds = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        Logger::Info(std::format("[TextureDiskCache] BC7 に圧縮して保存 {:016x} ({}x{}, {}, {:.0f} ms)", request.contentHash,
                                 image.GetMetadata().width, image.GetMetadata().height, usedGpu ? "GPU" : "CPU", milliseconds));
    }

    if (SUCCEEDED(comResult))
    {
        CoUninitialize();
    }
}

} // namespace TextureDiskCache
} // namespace Hagine
