#include "FrameUploadBuffer.h"
#include "DXCommandList.h"
#include "DirectXCommon.h"
#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <mutex>
#include <vector>

namespace Hagine {

static_assert(FrameUploadBuffer::kFrameCount == DXCommandList::kFrameCount, "FrameUploadBuffer::kFrameCount を DXCommandList と合わせる");

namespace {

constexpr size_t kPageSize = 64 * 1024;   // まとめて確保する1ページのバイト数
constexpr size_t kMinSlotSize = 256;      // 切り出す最小のバイト数（定数バッファの配置単位）
constexpr size_t kSizeClassCount = 5;     // 切り出す大きさの種類（256〜4096）
constexpr uint32_t kReleaseFrames = FrameUploadBuffer::kFrameCount + 1; // 解放から再利用までのフレーム数

/// <summary>
/// 切り出した領域の位置
/// </summary>
struct Slot
{
    uint32_t page = 0;   // ページの番号
    uint32_t offset = 0; // ページ先頭からのバイト位置
};

/// <summary>
/// アップロードヒープのページから定数バッファ用の領域を切り出す確保器
/// </summary>
class UploadPool
{
  public:
    /// <summary>
    /// インスタンスを取得（プロセス終了まで保持）
    /// </summary>
    static UploadPool &Get()
    {
        static UploadPool *instance = new UploadPool();
        return *instance;
    }

    /// <summary>
    /// 大きさの種類の番号を取得（範囲外は -1）
    /// </summary>
    static int SizeClassOf(size_t size)
    {
        size_t slotSize = kMinSlotSize;
        for (int i = 0; i < static_cast<int>(kSizeClassCount); ++i, slotSize *= 2)
        {
            if (size <= slotSize)
            {
                return i;
            }
        }
        return -1;
    }

    /// <summary>
    /// 領域を1つ切り出し
    /// </summary>
    bool Allocate(int sizeClass, Slot &outSlot, std::byte *&outMapped, D3D12_GPU_VIRTUAL_ADDRESS &outAddress)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (released_)
        {
            return false;
        }
        std::vector<Slot> &freeSlots = freeSlots_[sizeClass];
        if (freeSlots.empty() && !AddPage(sizeClass))
        {
            return false;
        }
        outSlot = freeSlots.back();
        freeSlots.pop_back();
        const Page &page = pages_[outSlot.page];
        outMapped = page.mapped + outSlot.offset;
        outAddress = page.address + outSlot.offset;
        return true;
    }

    /// <summary>
    /// 領域を解放待ちへ移動
    /// </summary>
    void Free(int sizeClass, const Slot &slot)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!released_)
        {
            pending_.push_back({sizeClass, slot, kReleaseFrames});
        }
    }

    /// <summary>
    /// GPU が使い終わった領域を再利用可能にする
    /// </summary>
    void EndFrame()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::erase_if(pending_, [this](PendingSlot &pending) {
            if (--pending.framesLeft != 0)
            {
                return false;
            }
            freeSlots_[pending.sizeClass].push_back(pending.slot);
            return true;
        });
    }

    /// <summary>
    /// 全てのページを解放
    /// </summary>
    void ReleaseAll()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pages_.clear();
        for (std::vector<Slot> &freeSlots : freeSlots_)
        {
            freeSlots.clear();
        }
        pending_.clear();
        released_ = true;
    }

  private:
    /// <summary>
    /// まとめて確保した1ページ
    /// </summary>
    struct Page
    {
        Microsoft::WRL::ComPtr<ID3D12Resource> resource; // バッファ
        std::byte *mapped = nullptr;                     // 書き込み位置
        D3D12_GPU_VIRTUAL_ADDRESS address = 0;           // GPU アドレス
    };

    /// <summary>
    /// 解放待ちの領域
    /// </summary>
    struct PendingSlot
    {
        int sizeClass = 0;       // 大きさの種類
        Slot slot{};             // 領域
        uint32_t framesLeft = 0; // 再利用までの残りフレーム数
    };

    /// <summary>
    /// ページを追加して領域に分割（末尾の1つ分は読み過ぎ対策の余白）
    /// </summary>
    bool AddPage(int sizeClass)
    {
        Page page;
        page.resource = DirectXCommon::GetInstance()->CreateBufferResource(kPageSize);
        if (!page.resource || FAILED(page.resource->Map(0, nullptr, reinterpret_cast<void **>(&page.mapped))))
        {
            return false;
        }
        page.address = page.resource->GetGPUVirtualAddress();

        const size_t slotSize = kMinSlotSize << sizeClass;
        const uint32_t pageIndex = static_cast<uint32_t>(pages_.size());
        for (size_t offset = kPageSize - slotSize * 2;; offset -= slotSize)
        {
            freeSlots_[sizeClass].push_back({pageIndex, static_cast<uint32_t>(offset)});
            if (offset == 0)
            {
                break;
            }
        }
        pages_.push_back(std::move(page));
        return true;
    }

    std::mutex mutex_;                                            // 確保・解放の排他
    std::vector<Page> pages_;                                     // 確保したページ
    std::array<std::vector<Slot>, kSizeClassCount> freeSlots_{}; // 大きさの種類ごとの空き領域
    std::vector<PendingSlot> pending_;                            // 解放待ちの領域
    bool released_ = false;                                       // 全て解放済みか
};

} // namespace

struct FrameUploadBuffer::PooledSlots
{
    int sizeClass = 0;              // 大きさの種類
    Slot slots[kFrameCount]{};      // フレームごとの領域
    uint32_t count = 0;             // 切り出し済みの数

    ~PooledSlots()
    {
        for (uint32_t i = 0; i < count; ++i)
        {
            UploadPool::Get().Free(sizeClass, slots[i]);
        }
    }
};

void FrameUploadBuffer::Create(size_t sizeInBytes)
{
    assert(sizeInBytes > 0);
    Reset();

    DirectXCommon *pDxCommon = DirectXCommon::GetInstance();
    for (uint32_t i = 0; i < kFrameCount; ++i)
    {
        resources_[i] = pDxCommon->CreateBufferResource(sizeInBytes);
        resources_[i]->Map(0, nullptr, reinterpret_cast<void **>(&mapped_[i]));
        gpuAddress_[i] = resources_[i]->GetGPUVirtualAddress();
    }
    cpuData_ = std::make_shared<std::byte[]>(sizeInBytes);
    size_ = sizeInBytes;
}

void FrameUploadBuffer::CreateConstant(size_t sizeInBytes)
{
    assert(sizeInBytes > 0);

    // 大きいバッファは個別に確保
    const int sizeClass = UploadPool::SizeClassOf(sizeInBytes);
    if (sizeClass < 0)
    {
        Create(sizeInBytes);
        return;
    }
    Reset();

    // フレーム数分の領域を切り出し
    auto pooled = std::make_shared<PooledSlots>();
    pooled->sizeClass = sizeClass;
    for (uint32_t i = 0; i < kFrameCount; ++i)
    {
        if (!UploadPool::Get().Allocate(sizeClass, pooled->slots[i], mapped_[i], gpuAddress_[i]))
        {
            Create(sizeInBytes);
            return;
        }
        ++pooled->count;
    }
    pooledSlots_ = std::move(pooled);
    cpuData_ = std::make_shared<std::byte[]>(sizeInBytes);
    size_ = sizeInBytes;
}

void FrameUploadBuffer::Reset()
{
    for (uint32_t i = 0; i < kFrameCount; ++i)
    {
        resources_[i].Reset();
        mapped_[i] = nullptr;
        gpuAddress_[i] = 0;
    }
    pooledSlots_.reset();
    cpuData_.reset();
    size_ = 0;
    version_ = 1;
    for (uint64_t &slotVersion : slotVersion_)
    {
        slotVersion = 0;
    }
}

D3D12_GPU_VIRTUAL_ADDRESS FrameUploadBuffer::Commit(size_t sizeInBytes) const
{
    if (!IsCreated())
    {
        return 0;
    }
    const size_t bytes = (sizeInBytes == 0) ? size_ : (std::min)(sizeInBytes, size_);
    const uint32_t frame = GetFrameIndex();
    std::memcpy(mapped_[frame], cpuData_.get(), bytes);
    if (bytes == size_)
    {
        slotVersion_[frame] = version_;
    }
    return gpuAddress_[frame];
}

D3D12_GPU_VIRTUAL_ADDRESS FrameUploadBuffer::CommitIfDirty() const
{
    if (!IsCreated())
    {
        return 0;
    }
    const uint32_t frame = GetFrameIndex();
    if (slotVersion_[frame] != version_)
    {
        std::memcpy(mapped_[frame], cpuData_.get(), size_);
        slotVersion_[frame] = version_;
    }
    return gpuAddress_[frame];
}

D3D12_GPU_VIRTUAL_ADDRESS FrameUploadBuffer::CommitRange(size_t offset, size_t sizeInBytes) const
{
    if (!IsCreated())
    {
        return 0;
    }
    const uint32_t frame = GetFrameIndex();
    if (offset < size_)
    {
        const size_t bytes = (std::min)(sizeInBytes, size_ - offset);
        std::memcpy(mapped_[frame] + offset, cpuData_.get() + offset, bytes);
    }
    return gpuAddress_[frame];
}

ID3D12Resource *FrameUploadBuffer::GetResource() const
{
    return GetResource(GetFrameIndex());
}

ID3D12Resource *FrameUploadBuffer::GetResource(uint32_t frame) const
{
    assert(!pooledSlots_ && "CreateConstant で確保したバッファはリソースを持たない");
    return resources_[frame].Get();
}

uint32_t FrameUploadBuffer::GetFrameIndex()
{
    return DirectXCommon::GetInstance()->GetFrameIndex();
}

void FrameUploadBuffer::EndFrame()
{
    UploadPool::Get().EndFrame();
}

void FrameUploadBuffer::ReleasePool()
{
    UploadPool::Get().ReleaseAll();
}

} // namespace Hagine
