#include "ParticleGroup.h"
#include "graphics/model/ModelManager.h"
#include "graphics/srv/SrvManager.h"
#include "fstream"
#include <algorithm>
#include <graphics/texture/TextureManager.h>

namespace Hagine {
std::unordered_map<std::string, ModelData> ParticleGroup::modelCache_;

namespace {
// SRV を返す（+1規約）
void FreeInstancingSrvs(uint32_t (&srvIndices)[FrameUploadBuffer::kFrameCount])
{
    for (uint32_t &srvIndex : srvIndices)
    {
        if (srvIndex != 0)
        {
            SrvManager::GetInstance()->FreeDeferred(srvIndex - 1);
            srvIndex = 0;
        }
    }
}

// フレームごとのバッファに SRV を作る（+1規約）
void CreateInstancingSrvs(const FrameUploadBuffer &buffer, uint32_t (&srvIndices)[FrameUploadBuffer::kFrameCount], uint32_t numElements)
{
    FreeInstancingSrvs(srvIndices);
    for (uint32_t frame = 0; frame < FrameUploadBuffer::kFrameCount; ++frame)
    {
        srvIndices[frame] = SrvManager::GetInstance()->Allocate() + 1;
        SrvManager::GetInstance()->CreateSRVforStructuredBuffer(srvIndices[frame], buffer.GetResource(frame), numElements, sizeof(ParticleForGPU));
    }
}
} // namespace

ParticleGroup::~ParticleGroup()
{
    // 確保したのはインスタンシング用の1つ。**渡すのは予約番号なので -1 する**（+1規約）。
    // 解放は数フレーム後。GPU がまだ前のフレームでこのスロットを読んでいる最中に
    // ディスクリプタを潰すと絵が壊れるため
    FreeInstancingSrvs(particleGroupData_.instancingSRVIndex);
    for (ViewInstancing &view : viewInstancing_)
    {
        FreeInstancingSrvs(view.srvIndex);
    }
}

ParticleGroup::ViewInstancing &ParticleGroup::AcquireViewInstancing(int view)
{
    ViewInstancing &target = viewInstancing_[(view > 0 && view < RenderView::kMaxViews) ? view : 0];
    if (!target.resource.IsCreated())
    {
        target.resource.Create(sizeof(ParticleForGPU) * kNumMaxInstance);
        target.data = target.resource.GetData<ParticleForGPU>();
        CreateInstancingSrvs(target.resource, target.srvIndex, kNumMaxInstance);
    }
    return target;
}

uint32_t ParticleGroup::CommitInstancing()
{
    const uint32_t count = (std::max)(particleGroupData_.instanceCount, 1u);
    particleGroupData_.instancingResource.Commit(sizeof(ParticleForGPU) * count);
    return particleGroupData_.instancingSRVIndex[FrameUploadBuffer::GetFrameIndex()];
}

uint32_t ParticleGroup::CommitViewInstancing(ViewInstancing &instancing)
{
    const uint32_t count = (std::max)(instancing.count, 1u);
    instancing.resource.Commit(sizeof(ParticleForGPU) * count);
    return instancing.srvIndex[FrameUploadBuffer::GetFrameIndex()];
}

void ParticleGroup::Initialize()
{
}

void ParticleGroup::Update()
{
}
ParticleGroupData ParticleGroup::CreateParticleGroup(const std::string &groupName, const std::string &filename, const std::string &texturePath)
{
    particleGroupData_.groupName = groupName;
    modelFilePath_ = filename;
    // 読み込みが返したキーでそのまま引く（パスで引き直すと別の実体が返りうる）
    pModel_ = ModelManager::GetInstance()->FindModelByKey(ModelManager::GetInstance()->LoadModel(filename));
    modelData_ = pModel_->GetModelData();
    CreateVertexData();
    CreateIndexResource();
    // マテリアルが複数ある場合は最初のものを使う
    particleGroupData_.materials.clear();
    if (texturePath.empty())
    {
        if (!modelData_.materials.empty())
        {
            particleGroupData_.materials = ForParticleMaterials(modelData_.materials);
        }
        else
        {
            particleGroupData_.materials.push_back(ParticleMaterial{});
        }
    }
    else
    {
        ParticleMaterial mat;
        mat.textureFilePath = texturePath;
        mat.textureIndex = TextureManager::GetInstance()->GetTextureIndexByFilePath(texturePath);
        particleGroupData_.materials.push_back(mat);
    }
    // すべてのマテリアルのテクスチャをロード
    for (auto &mat : particleGroupData_.materials)
    {
        TextureManager::GetInstance()->LoadTexture(mat.textureFilePath);
        mat.textureIndex = TextureManager::GetInstance()->GetTextureIndexByFilePath(mat.textureFilePath);
    }
    particleGroupData_.instancingResource = FrameUploadBuffer{};
    particleGroupData_.instancingResource.Create(sizeof(ParticleForGPU) * kNumMaxInstance);
    particleGroupData_.instancingData = particleGroupData_.instancingResource.GetData<ParticleForGPU>();
    // 作り直した場合は前の枠を捨ててから取り直す
    CreateInstancingSrvs(particleGroupData_.instancingResource, particleGroupData_.instancingSRVIndex, kNumMaxInstance);

    CreateMaterial();
    particleGroupData_.instanceCount = 0;
    return particleGroupData_;
}

ParticleGroupData ParticleGroup::CreatePrimitiveParticleGroup(const std::string &groupName, PrimitiveType type, const std::string &texturePath)
{
    particleGroupData_.groupName = groupName;
    type_ = type;
    pModel_ = ModelManager::GetInstance()->FindModelByKey(ModelManager::GetInstance()->CreatePrimitiveModel(type, texturePath));
    TextureManager::GetInstance()->LoadTexture(texturePath);
    modelData_ = pModel_->GetModelData();
    CreateVertexData();
    CreateIndexResource();
    // マテリアルが複数ある場合は最初のものを使う
    particleGroupData_.materials.clear();
    if (texturePath.empty())
    {
        if (!modelData_.materials.empty())
        {
            particleGroupData_.materials = ForParticleMaterials(modelData_.materials);
        }
        else
        {
            particleGroupData_.materials.push_back(ParticleMaterial{});
        }
    }
    else
    {
        ParticleMaterial mat;
        mat.textureFilePath = texturePath;
        mat.textureIndex = TextureManager::GetInstance()->GetTextureIndexByFilePath(texturePath);
        particleGroupData_.materials.push_back(mat);
    }
    // すべてのマテリアルのテクスチャをロード
    for (auto &mat : particleGroupData_.materials)
    {
        TextureManager::GetInstance()->LoadTexture(mat.textureFilePath);
        mat.textureIndex = TextureManager::GetInstance()->GetTextureIndexByFilePath(mat.textureFilePath);
    }
    particleGroupData_.instancingResource = FrameUploadBuffer{};
    particleGroupData_.instancingResource.Create(sizeof(ParticleForGPU) * kNumMaxInstance);
    particleGroupData_.instancingData = particleGroupData_.instancingResource.GetData<ParticleForGPU>();
    // 作り直した場合は前の枠を捨ててから取り直す
    CreateInstancingSrvs(particleGroupData_.instancingResource, particleGroupData_.instancingSRVIndex, kNumMaxInstance);

    CreateMaterial();
    particleGroupData_.instanceCount = 0;
    return particleGroupData_;
}

void ParticleGroup::CreateVertexData()
{
    // 複数メッシュ対応: 全メッシュの頂点を連結
    std::vector<VertexData> allVertices;
    for (const auto &mesh : modelData_.meshes)
    {
        allVertices.insert(allVertices.end(), mesh.vertices.begin(), mesh.vertices.end());
    }
    vertexResource_ = ParticleCommon::GetInstance()->GetDxCommon()->CreateBufferResource(sizeof(VertexData) * allVertices.size());
    vertexBufferView_.BufferLocation = vertexResource_->GetGPUVirtualAddress();
    vertexBufferView_.SizeInBytes = UINT(sizeof(VertexData) * allVertices.size());
    vertexBufferView_.StrideInBytes = sizeof(VertexData);
    vertexResource_->Map(0, nullptr, reinterpret_cast<void **>(&pVertexData_));
    std::memcpy(pVertexData_, allVertices.data(), sizeof(VertexData) * allVertices.size());
}

void ParticleGroup::CreateIndexResource()
{
    // 複数メッシュ対応: 全メッシュのインデックスを連結し、頂点オフセットを考慮
    std::vector<uint32_t> allIndices;
    uint32_t vertexOffset = 0;
    for (const auto &mesh : modelData_.meshes)
    {
        for (auto idx : mesh.indices)
        {
            allIndices.push_back(idx + vertexOffset);
        }
        vertexOffset += static_cast<uint32_t>(mesh.vertices.size());
    }
    indexResource_ = ParticleCommon::GetInstance()->GetDxCommon()->CreateBufferResource(sizeof(uint32_t) * allIndices.size());
    indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
    indexBufferView_.SizeInBytes = UINT(sizeof(uint32_t) * allIndices.size());
    indexBufferView_.Format = DXGI_FORMAT_R32_UINT;
    indexResource_->Map(0, nullptr, reinterpret_cast<void **>(&indexData_));
    std::memcpy(indexData_, allIndices.data(), sizeof(uint32_t) * allIndices.size());
}

void ParticleGroup::CreateMaterial()
{
    // Sprite用のマテリアルリソースをつくる
    materialResource_ = ParticleCommon::GetInstance()->GetDxCommon()->CreateBufferResource(sizeof(ParticleMaterial));
    // 書き込むためのアドレスを取得
    materialResource_->Map(0, nullptr, reinterpret_cast<void **>(&pMaterialData_));
    pMaterialData_->color = Vector4(1.0f, 1.0f, 1.0f, 1.0f);
    pMaterialData_->uvTransform = MakeIdentity4x4();
}
} // namespace Hagine
