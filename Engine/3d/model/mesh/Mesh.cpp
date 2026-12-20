#define NOMINMAX
#include "Mesh.h"
#include "DirectXCommon.h"
#include <algorithm>

namespace Hagine {
void Mesh::Initialize(const MeshData &data)
{
    pDxCommon_ = DirectXCommon::GetInstance();

    vertexCount_ = static_cast<uint32_t>(data.vertices.size());
    indexCount_ = static_cast<uint32_t>(data.indices.size());

    CreateVertexData(data.vertices);
    CreateIndexResource(data.indices);
}

void Mesh::InitializeShared(Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource, Microsoft::WRL::ComPtr<ID3D12Resource> indexResource,
                            uint32_t vertexCount, uint32_t indexCount)
{
    pDxCommon_ = DirectXCommon::GetInstance();

    vertexCount_ = vertexCount;
    indexCount_ = indexCount;

    vertexResource_ = std::move(vertexResource);
    vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
    vertexBufferView_.SizeInBytes = UINT(sizeof(VertexData) * vertexCount_);
    vertexBufferView_.StrideInBytes = sizeof(VertexData);

    indexResource_ = std::move(indexResource);
    indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
    indexBufferView_.SizeInBytes = UINT(sizeof(uint32_t) * indexCount_);
    indexBufferView_.Format = DXGI_FORMAT_R32_UINT;
}

void Mesh::PrimitiveInitialize(const PrimitiveType &type)
{
    meshData_.vertices = PrimitiveModel::GetInstance()->GetPrimitiveData(type).vertices;
    meshData_.indices = PrimitiveModel::GetInstance()->GetPrimitiveData(type).indices;
}

void Mesh::PrimitiveInitialize(const PrimitiveType &type, const PrimitiveParams &params)
{
    auto data = PrimitiveModel::GetInstance()->BuildParametricData(type, params);
    meshData_.vertices = data.vertices;
    meshData_.indices = data.indices;
}

void Mesh::InitializeDynamic(uint32_t vertexCapacity, uint32_t indexCapacity)
{
    pDxCommon_ = DirectXCommon::GetInstance();
    isDynamic_ = true;
    vertexCount_ = 0;
    indexCount_ = 0;

    // 最低3個を確保
    AllocateDynamicBuffers((std::max)(vertexCapacity, 3u), (std::max)(indexCapacity, 3u));

    // 空の状態で先頭スロットへビューを設定
    dynamicSlot_ = 0;
    vertexResource_ = dynamicVertexResource_[0];
    indexResource_ = dynamicIndexResource_[0];
    vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
    vertexBufferView_.SizeInBytes = 0;
    vertexBufferView_.StrideInBytes = sizeof(VertexData);
    indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
    indexBufferView_.SizeInBytes = 0;
    indexBufferView_.Format = DXGI_FORMAT_R32_UINT;
}

void Mesh::AllocateDynamicBuffers(uint32_t vertexCapacity, uint32_t indexCapacity)
{
    for (uint32_t i = 0; i < kDynamicBufferCount; ++i)
    {
        dynamicVertexResource_[i] = pDxCommon_->CreateBufferResource(sizeof(VertexData) * vertexCapacity);
        dynamicVertexResource_[i]->Map(0, nullptr, reinterpret_cast<void **>(&pDynamicVertexData_[i]));

        dynamicIndexResource_[i] = pDxCommon_->CreateBufferResource(sizeof(uint32_t) * indexCapacity);
        dynamicIndexResource_[i]->Map(0, nullptr, reinterpret_cast<void **>(&pDynamicIndexData_[i]));
    }
    vertexCapacity_ = vertexCapacity;
    indexCapacity_ = indexCapacity;
}

void Mesh::InitializeGpuWritable(uint32_t maxVertexCount)
{
    pDxCommon_ = DirectXCommon::GetInstance();
    isGpuWritable_ = true;

    // 3の倍数へ切り下げ（最低1枚）
    const uint32_t capacity = (std::max)(maxVertexCount - (maxVertexCount % 3), 3u);
    vertexCount_ = capacity;
    indexCount_ = capacity;

    // 頂点バッファを DEFAULT ヒープ + UAV で作成（状態は暗黙の昇格・減衰）

    vertexResource_ = pDxCommon_->CreateBufferResource(sizeof(VertexData) * capacity, true);
    vertexResource_->SetName(L"GpuWritableVertexBuffer");
    vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
    vertexBufferView_.SizeInBytes = static_cast<UINT>(sizeof(VertexData) * capacity);
    vertexBufferView_.StrideInBytes = sizeof(VertexData);

    // インデックスを 0,1,2,... の固定並びで設定
    indexResource_ = pDxCommon_->CreateBufferResource(sizeof(uint32_t) * capacity);
    indexResource_->Map(0, nullptr, reinterpret_cast<void **>(&pIndexData_));
    for (uint32_t i = 0; i < capacity; ++i)
    {
        pIndexData_[i] = i;
    }
    indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
    indexBufferView_.SizeInBytes = static_cast<UINT>(sizeof(uint32_t) * capacity);
    indexBufferView_.Format = DXGI_FORMAT_R32_UINT;
}

void Mesh::Rebuild(MeshData &&data)
{
    assert(isDynamic_ && "Rebuild は InitializeDynamic した Mesh にしか使えません");

    meshData_ = std::move(data);
    vertexCount_ = static_cast<uint32_t>(meshData_.vertices.size());
    indexCount_ = static_cast<uint32_t>(meshData_.indices.size());

    if (vertexCount_ > vertexCapacity_ || indexCount_ > indexCapacity_)
    {
        // GPU の完了を待って確保し直し

        pDxCommon_->WaitForGPU();
        const uint32_t newVertexCapacity = (std::max)(vertexCount_, vertexCapacity_ * 2);
        const uint32_t newIndexCapacity = (std::max)(indexCount_, indexCapacity_ * 2);
        AllocateDynamicBuffers(newVertexCapacity, newIndexCapacity);
        dynamicSlot_ = 0;
    }
    else
    {
        // 書き込み先のスロットを切り替え
        dynamicSlot_ = (dynamicSlot_ + 1) % kDynamicBufferCount;
    }

    if (vertexCount_ > 0)
    {
        std::memcpy(pDynamicVertexData_[dynamicSlot_], meshData_.vertices.data(),
                    sizeof(VertexData) * vertexCount_);
    }
    if (indexCount_ > 0)
    {
        std::memcpy(pDynamicIndexData_[dynamicSlot_], meshData_.indices.data(),
                    sizeof(uint32_t) * indexCount_);
    }

    // ビューを今回書いたスロットに向け直す
    vertexResource_ = dynamicVertexResource_[dynamicSlot_];
    indexResource_ = dynamicIndexResource_[dynamicSlot_];
    vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
    vertexBufferView_.SizeInBytes = static_cast<UINT>(sizeof(VertexData) * vertexCount_);
    vertexBufferView_.StrideInBytes = sizeof(VertexData);
    indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
    indexBufferView_.SizeInBytes = static_cast<UINT>(sizeof(uint32_t) * indexCount_);
    indexBufferView_.Format = DXGI_FORMAT_R32_UINT;
}

void Mesh::CreateVertexData(const std::vector<VertexData> &vertices)
{
    // VRAM へ配置（加速構造の作成用に NON_PIXEL_SHADER_RESOURCE も付与）
    const size_t sizeInBytes = sizeof(VertexData) * (std::max)(vertices.size(), size_t(1));
    std::vector<VertexData> fallback;
    const void *source = vertices.data();
    if (vertices.empty())
    {
        fallback.resize(1);
        source = fallback.data();
    }
    vertexResource_ = pDxCommon_->CreateStaticBuffer(
        source, sizeInBytes, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    // リソースの先頭のアドレスから使用
    vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
    vertexBufferView_.SizeInBytes = UINT(sizeof(VertexData) * vertices.size());
    // 1頂点あたりのサイズ
    vertexBufferView_.StrideInBytes = sizeof(VertexData);
}

void Mesh::CreateIndexResource(const std::vector<uint32_t> &indices)
{
    const size_t sizeInBytes = sizeof(uint32_t) * (std::max)(indices.size(), size_t(1));
    const uint32_t zero = 0;
    const void *source = indices.empty() ? static_cast<const void *>(&zero) : indices.data();
    indexResource_ = pDxCommon_->CreateStaticBuffer(
        source, sizeInBytes, D3D12_RESOURCE_STATE_INDEX_BUFFER | D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE);
    pIndexData_ = nullptr;
    indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
    indexBufferView_.SizeInBytes = UINT(sizeof(uint32_t) * indices.size());
    indexBufferView_.Format = DXGI_FORMAT_R32_UINT;
}
} // namespace Hagine
