#include "FrameUploadBuffer.h"
#include "DXCommandList.h"
#include "DirectXCommon.h"
#include <algorithm>
#include <cassert>
#include <cstring>

namespace Hagine {

static_assert(FrameUploadBuffer::kFrameCount == DXCommandList::kFrameCount, "FrameUploadBuffer::kFrameCount を DXCommandList と合わせる");

void FrameUploadBuffer::Create(size_t sizeInBytes)
{
    assert(sizeInBytes > 0);
    Reset();

    DirectXCommon *pDxCommon = DirectXCommon::GetInstance();
    for (uint32_t i = 0; i < kFrameCount; ++i)
    {
        resources_[i] = pDxCommon->CreateBufferResource(sizeInBytes);
        resources_[i]->Map(0, nullptr, reinterpret_cast<void **>(&mapped_[i]));
    }
    cpuData_ = std::make_shared<std::byte[]>(sizeInBytes);
    size_ = sizeInBytes;
}

void FrameUploadBuffer::Reset()
{
    for (uint32_t i = 0; i < kFrameCount; ++i)
    {
        resources_[i].Reset();
        mapped_[i] = nullptr;
    }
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
    return resources_[frame]->GetGPUVirtualAddress();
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
    return resources_[frame]->GetGPUVirtualAddress();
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
    return resources_[frame]->GetGPUVirtualAddress();
}

ID3D12Resource *FrameUploadBuffer::GetResource() const
{
    return resources_[GetFrameIndex()].Get();
}

uint32_t FrameUploadBuffer::GetFrameIndex()
{
    return DirectXCommon::GetInstance()->GetFrameIndex();
}

} // namespace Hagine
