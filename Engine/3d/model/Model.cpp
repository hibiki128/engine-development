#include "Model.h"
#include "ModelCache.h"
#include "frame/Frame.h"
#include "graphics/texture/TextureManager.h"
#include "object/Object3dCommon.h"
#include "fstream"
#include "MyMath.h"
#include "sstream"
#include <algorithm>
#include <unordered_map>
#include <asset/AssetReport.h>
#include <debug/log/Logger.h>
#include <render/raytracing/RaytracingScene.h>
#include <shadow/ShadowMap.h>
#include <skybox/SkyBox.h>
#include <asset/AssetPath.h>
#include <filesystem>

namespace Hagine {
namespace {

/// <summary>
/// UTF-8 の文字列から path を作成
/// </summary>
std::filesystem::path Utf8Path(const std::string &utf8)
{
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

/// <summary>
/// path を "/" 区切りの UTF-8 文字列に変換
/// </summary>
std::string Utf8String(const std::filesystem::path &path)
{
    const std::u8string utf8 = path.generic_u8string();
    return std::string(utf8.begin(), utf8.end());
}

/// <summary>
/// URI のエスケープ（"%20" など）を復元
/// </summary>
std::string DecodePercent(const std::string &text)
{
    const auto hexValue = [](char c) -> int {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        return -1;
    };
    std::string result;
    result.reserve(text.size());
    for (size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] == '%' && i + 2 < text.size())
        {
            const int high = hexValue(text[i + 1]);
            const int low = hexValue(text[i + 2]);
            if (high >= 0 && low >= 0)
            {
                result += static_cast<char>(high * 16 + low);
                i += 2;
                continue;
            }
        }
        result += text[i];
    }
    return result;
}

/// <summary>
/// モデルに書かれたテクスチャのパスを images ルートからの相対パスに変換
/// </summary>
/// <param name="modelsRoot">models ルート（ModelsRoot の結果）</param>
/// <param name="modelFile">models ルートからのモデルの相対パス</param>
/// <param name="rawPath">モデルに書かれたテクスチャのパス</param>
/// <returns>std::string: TextureManager に渡すパス</returns>
std::string ResolveModelTexturePath(const std::string &modelsRoot, const std::string &modelFile, const std::string &rawPath)
{
    std::string raw = rawPath;
    std::replace(raw.begin(), raw.end(), '\\', '/');
    if (raw.empty())
    {
        return "debug/white1x1.png";
    }
    // 埋め込みテクスチャ（"*0" など）は非対応
    if (raw.front() == '*')
    {
        Logger::Warn("[Model] \"" + modelFile + "\" のテクスチャはモデルに埋め込まれていて読めません。"
                     "テクスチャを別ファイルで書き出してください（glTF なら「glTF Separate」）");
        return "debug/white1x1.png";
    }

    std::vector<std::string> names = {raw};
    if (const std::string decoded = DecodePercent(raw); decoded != raw)
    {
        names.push_back(decoded);
    }

    // モデルと同じフォルダ基準で検索（書かれたパス → ファイル名のみ）
    const std::filesystem::path root = Utf8Path(modelsRoot);
    const std::filesystem::path modelDir = Utf8Path(modelFile).parent_path();
    for (const std::string &name : names)
    {
        const std::filesystem::path texture = Utf8Path(name);
        std::vector<std::filesystem::path> candidates;
        if (texture.is_relative())
        {
            candidates.push_back((modelDir / texture).lexically_normal());
        }
        candidates.push_back((modelDir / texture.filename()).lexically_normal());

        for (const std::filesystem::path &candidate : candidates)
        {
            std::error_code ec;
            if (!std::filesystem::is_regular_file(root / candidate, ec))
            {
                continue;
            }
            // images ルートからの相対パスに変換
            std::string relative = Utf8String((std::filesystem::path("../models") / candidate).lexically_normal());
            if (relative.starts_with("../images/"))
            {
                relative.erase(0, std::string("../images/").size());
            }
            return relative;
        }
    }

    // images ルート基準で検索
    for (const std::string &name : names)
    {
        std::error_code ec;
        if (std::filesystem::is_regular_file(Utf8Path(AssetPath::Image(name)), ec))
        {
            return name;
        }
    }
    // 見つからない場合は元のパス
    return raw;
}

} // namespace

void Model::Initialize(ModelCommon *modelCommon)
{
    pModelCommon_ = modelCommon;
    pSrvManager_ = SrvManager::GetInstance();
}

std::unordered_map<std::string, std::weak_ptr<Model::SharedSource>> &Model::SharedSources()
{
    // ファイルのパスごとの共有の読み込み結果
    static std::unordered_map<std::string, std::weak_ptr<SharedSource>> sharedSources;
    return sharedSources;
}

void Model::ForgetSharedSource(const std::string &filename)
{
    // 共有の読み込み結果を破棄（次はファイルから読み直し）
    auto &sharedSources = SharedSources();
    const std::string suffix = "/" + filename;
    for (auto it = sharedSources.begin(); it != sharedSources.end();)
    {
        const std::string &key = it->first;
        const bool matches = key.size() >= suffix.size() && key.compare(key.size() - suffix.size(), suffix.size(), suffix) == 0;
        it = matches ? sharedSources.erase(it) : std::next(it);
    }
}

std::shared_ptr<Model::SharedSource> Model::FindSharedSource(const std::string &filePath)
{
    auto &sharedSources = SharedSources();
    auto it = sharedSources.find(filePath);
    if (it == sharedSources.end())
    {
        return nullptr;
    }
    std::shared_ptr<SharedSource> source = it->second.lock();
    if (!source)
    {
        return nullptr;
    }

    // ファイル更新後の物は対象外
    std::error_code timeError;
    const std::filesystem::file_time_type writeTime = std::filesystem::last_write_time(Utf8Path(filePath), timeError);
    if (timeError || source->writeTime != writeTime)
    {
        return nullptr;
    }
    return source;
}

bool Model::HasSharedSource(const std::string &directorypath, const std::string &filename)
{
    return FindSharedSource(directorypath + "/" + filename) != nullptr;
}

void Model::CreateModel(const std::string &directorypath, const std::string &filename)
{
    // 同じファイルの読み込み結果とバッファを共有
    std::shared_ptr<SharedSource> source = FindSharedSource(directorypath + "/" + filename);
    if (!source)
    {
        CreateModelFromParsed(directorypath, filename, ParseFile(directorypath, filename));
        return;
    }

    directorypath_ = directorypath;
    filename_ = filename;
    isGltf_ = filename_.ends_with(".gltf");
    const ModelData &data = source->data;
    meshes_.resize(data.meshes.size());
    for (size_t i = 0; i < data.meshes.size(); ++i)
    {
        meshes_[i] = std::make_unique<Mesh>();
        meshes_[i]->InitializeShared(source->vertexBuffers[i], source->indexBuffers[i],
                                     static_cast<uint32_t>(data.meshes[i].vertices.size()),
                                     static_cast<uint32_t>(data.meshes[i].indices.size()));
    }
    sharedSource_ = std::move(source);
    CalcLocalBounds();
}

void Model::CreateModelFromParsed(const std::string &directorypath, const std::string &filename, ParsedFile &&parsed)
{
    // パスを記録
    directorypath_ = directorypath;
    filename_ = filename;
    isGltf_ = filename_.ends_with(".gltf");
    const std::string filePath = directorypath_ + "/" + filename_;

    // 読み込み失敗の通知
    if (parsed.data.loadFailed)
    {
        AssetReport::Failed("モデル", filePath, parsed.failReason, parsed.failHint);
    }

    modelData_ = std::move(parsed.data);

    // 各メッシュの GPU バッファを作成
    meshes_.resize(modelData_.meshes.size());
    for (size_t i = 0; i < modelData_.meshes.size(); ++i)
    {
        meshes_[i] = std::make_unique<Mesh>();
        meshes_[i]->Initialize(modelData_.meshes[i]);
    }

    // 読み込み結果とバッファを共有用に保持
    if (parsed.hasWriteTime)
    {
        auto created = std::make_shared<SharedSource>();
        created->writeTime = parsed.writeTime;
        created->data = std::move(modelData_);
        modelData_ = ModelData{};
        for (const std::unique_ptr<Mesh> &mesh : meshes_)
        {
            created->vertexBuffers.push_back(mesh->GetVertexResource());
            created->indexBuffers.push_back(mesh->GetIndexResource());
        }
        SharedSources()[filePath] = created;
        sharedSource_ = std::move(created);
    }

    CalcLocalBounds();
}

void Model::CreatePrimitiveModel(const PrimitiveType &type, std::string texPath)
{
    // プリミティブモデルは単一メッシュ・単一マテリアル
    meshes_.resize(1);
    modelData_.meshes.resize(1);

    // メッシュの初期化
    meshes_[0] = std::make_unique<Mesh>();
    meshes_[0]->PrimitiveInitialize(type);
    modelData_.meshes[0] = std::move(meshes_[0]->GetMeshData());
    meshes_[0]->Initialize(modelData_.meshes[0]);

    // メッシュのマテリアルインデックスを設定
    modelData_.meshes[0].materialIndex = 0;

    CalcLocalBounds();
}

void Model::CreatePrimitiveModel(const PrimitiveType &type, std::string texPath, const PrimitiveParams &params)
{
    (void)texPath;
    // プリミティブモデルは単一メッシュ・単一マテリアル
    meshes_.resize(1);
    modelData_.meshes.resize(1);

    meshes_[0] = std::make_unique<Mesh>();
    meshes_[0]->PrimitiveInitialize(type, params); // 分割数・形状パラメータ反映
    modelData_.meshes[0] = std::move(meshes_[0]->GetMeshData());
    meshes_[0]->Initialize(modelData_.meshes[0]);
    modelData_.meshes[0].materialIndex = 0;

    CalcLocalBounds();
}

void Model::CreateDynamicModel(uint32_t vertexCapacity, uint32_t indexCapacity)
{
    // 動的メッシュは単一メッシュ・単一マテリアル
    meshes_.resize(1);
    modelData_.meshes.resize(1);

    meshes_[0] = std::make_unique<Mesh>();
    meshes_[0]->InitializeDynamic(vertexCapacity, indexCapacity);

    // materialIndex の受け渡し用（頂点は Mesh 側で保持）
    modelData_.meshes[0] = MeshData{};
    modelData_.meshes[0].materialIndex = 0;

    CalcLocalBounds();
}

void Model::RebuildDynamicMesh(MeshData &&data)
{
    if (meshes_.empty() || !meshes_[0] || !meshes_[0]->IsDynamic())
    {
        return;
    }
    meshes_[0]->Rebuild(std::move(data));
    // 生成後の実サイズでレイ判定用の AABB を再計算
    CalcLocalBounds();
}

void Model::CreateGpuWritableModel(uint32_t maxVertexCount)
{
    // 動的メッシュと同じく単一メッシュ・単一マテリアル
    meshes_.resize(1);
    modelData_.meshes.resize(1);

    meshes_[0] = std::make_unique<Mesh>();
    meshes_[0]->InitializeGpuWritable(maxVertexCount);

    // materialIndex の受け渡し用（頂点は GPU 側のみ）
    modelData_.meshes[0] = MeshData{};
    modelData_.meshes[0].materialIndex = 0;

    // 境界は単位サイズ（ギズモの選択用）
    CalcLocalBounds();
}

ID3D12Resource *Model::GetGpuVertexResource() const
{
    if (meshes_.empty() || !meshes_[0] || !meshes_[0]->IsGpuWritable())
    {
        return nullptr;
    }
    return meshes_[0]->GetGpuVertexResource();
}

uint32_t Model::GetGpuVertexCapacity() const
{
    if (meshes_.empty() || !meshes_[0] || !meshes_[0]->IsGpuWritable())
    {
        return 0;
    }
    return meshes_[0]->GetVertexCount();
}

void Model::CalcLocalBounds()
{
    bool hasVertex = false;
    Vector3 minPoint = {0.0f, 0.0f, 0.0f};
    Vector3 maxPoint = {0.0f, 0.0f, 0.0f};

    // 頂点から範囲を算出（動的メッシュは Mesh 側、それ以外はモデルデータ側）
    const ModelData &data = GetModelData();
    for (size_t i = 0; i < meshes_.size(); ++i)
    {
        const Mesh *pMesh = meshes_[i].get();
        if (!pMesh)
        {
            continue;
        }
        const MeshData *pSource = pMesh->IsDynamic() ? &pMesh->GetMeshData() : (i < data.meshes.size() ? &data.meshes[i] : nullptr);
        if (!pSource)
        {
            continue;
        }
        for (const VertexData &vertex : pSource->vertices)
        {
            const Vector3 position = {vertex.position.x, vertex.position.y, vertex.position.z};
            if (!hasVertex)
            {
                minPoint = position;
                maxPoint = position;
                hasVertex = true;
                continue;
            }
            minPoint.x = (std::min)(minPoint.x, position.x);
            minPoint.y = (std::min)(minPoint.y, position.y);
            minPoint.z = (std::min)(minPoint.z, position.z);
            maxPoint.x = (std::max)(maxPoint.x, position.x);
            maxPoint.y = (std::max)(maxPoint.y, position.y);
            maxPoint.z = (std::max)(maxPoint.z, position.z);
        }
    }

    if (!hasVertex)
    {
        // 頂点が無いモデルは単位サイズ
        localBounds_ = {{-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}};
        return;
    }

    // 厚みが0の軸に最小の厚みを付与
    constexpr float kMinHalfExtent = 0.01f;
    float halfExtent[3] = {
        (maxPoint.x - minPoint.x) * 0.5f,
        (maxPoint.y - minPoint.y) * 0.5f,
        (maxPoint.z - minPoint.z) * 0.5f};
    float center[3] = {
        (maxPoint.x + minPoint.x) * 0.5f,
        (maxPoint.y + minPoint.y) * 0.5f,
        (maxPoint.z + minPoint.z) * 0.5f};
    for (int axis = 0; axis < 3; ++axis)
    {
        halfExtent[axis] = (std::max)(halfExtent[axis], kMinHalfExtent);
    }

    localBounds_.min = {center[0] - halfExtent[0], center[1] - halfExtent[1], center[2] - halfExtent[2]};
    localBounds_.max = {center[0] + halfExtent[0], center[1] + halfExtent[1], center[2] + halfExtent[2]};
}

void Model::Update()
{
    if (!IsSkinned())
    {
        return;
    }
    ID3D12GraphicsCommandList *pCommandList = pModelCommon_->GetDxCommon()->GetCommandList().Get();
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    AppendSkinningBeginBarrier(barriers);
    if (!barriers.empty())
    {
        pCommandList->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    }
    DispatchSkinning(pCommandList);
    barriers.clear();
    AppendSkinningEndBarrier(barriers);
    pCommandList->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
}

void Model::AppendSkinningBeginBarrier(std::vector<D3D12_RESOURCE_BARRIER> &outBarriers)
{
    if (!IsSkinned() || !skinOutputInVertexState_)
    {
        return; // 初回は作成時の UAV 状態
    }
    // VERTEX → UAV（2フレーム目以降）
    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = pSkin_->GetOutputVertexResource();
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    outBarriers.push_back(barrier);
}

void Model::DispatchSkinning(ID3D12GraphicsCommandList *pCommandList)
{
    if (!IsSkinned())
    {
        return;
    }
    pSkin_->UpdateInputVertices(GetModelData());
    pSkin_->ExecuteSkinning(pCommandList);
}

void Model::AppendSkinningEndBarrier(std::vector<D3D12_RESOURCE_BARRIER> &outBarriers)
{
    if (!IsSkinned())
    {
        return;
    }
    // レイトレーシングの加速構造へ今のポーズを反映（BLAS 作成時は NON_PIXEL_SHADER_RESOURCE を経由）
    D3D12_RESOURCE_STATES stateBeforeVertex = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
    if (RaytracingScene::GetInstance()->BuildSkinnedBlas(this))
    {
        stateBeforeVertex = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    }

    // → VERTEX
    D3D12_RESOURCE_BARRIER barrier = {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = pSkin_->GetOutputVertexResource();
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = stateBeforeVertex;
    barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER;
    outBarriers.push_back(barrier);

    skinOutputInVertexState_ = true;
}

void Model::Draw(const std::vector<std::unique_ptr<Material>> &materials, std::vector<ObjColor> &color, bool lighting, bool reflect, uint32_t instanceCount)
{
    ID3D12GraphicsCommandList *pCommandList = pModelCommon_->GetDxCommon()->GetCommandList().Get();

    // バインド中のルートシグネチャを取得
    const ShaderRootSignature *rootSignature = PipelineManager::GetInstance()->GetCurrentRootSignature();
    assert(rootSignature && "モデルを描くパイプラインのルートシグネチャが未生成です");

    INT vertexOffset = 0;

    for (size_t meshIndex = 0; meshIndex < meshes_.size(); ++meshIndex)
    {
        Mesh *currentMesh = meshes_[meshIndex].get();
        uint32_t materialIndex = GetModelData().meshes[meshIndex].materialIndex;
        if (materialIndex >= materials.size())
        {
            materialIndex = 0;
        }
        Material *currentMaterial = materials[materialIndex].get();

        // インデックスバッファ設定
        D3D12_INDEX_BUFFER_VIEW indexBufferView = currentMesh->GetIndexBufferView();
        pCommandList->IASetIndexBuffer(&indexBufferView);

        // 頂点バッファ設定 - アニメーション有無で使用するバッファを切り替え
        if (IsSkinned())
        {
            // スキニング後の頂点バッファのみを使用
            D3D12_VERTEX_BUFFER_VIEW vbv = pSkin_->GetOutputVertexBufferView();
            pCommandList->IASetVertexBuffers(0, 1, &vbv);

            // パレット情報をシェーダーに渡す（頂点シェーダーの t0）
            pSrvManager_->SetGraphicsRootDescriptorTable(
                rootSignature->GetSrvIndex(0, D3D12_SHADER_VISIBILITY_VERTEX), pSkin_->GetPaletteSrvIndex());
            vertexOffset = static_cast<INT>(pSkin_->GetMeshVertexOffset(meshIndex));
        }
        else
        {
            // 元の頂点バッファを使用
            D3D12_VERTEX_BUFFER_VIEW vbv = currentMesh->GetVertexBufferView();
            pCommandList->IASetVertexBuffers(0, 1, &vbv);
        }

        // 環境マップ（t1）
        pCommandList->SetGraphicsRootDescriptorTable(
            rootSignature->GetSrvIndex(1, D3D12_SHADER_VISIBILITY_PIXEL),
            pSrvManager_->GetGPUDescriptorHandle(SkyBox::GetInstance()->GetTextureIndex()));

        // シャドウマップ・ノーマルマップをバインド
        {
            ShadowMap *shadowMap = ShadowMap::GetInstance();
            pSrvManager_->SetGraphicsRootDescriptorTable(
                rootSignature->GetSrvIndex(2, D3D12_SHADER_VISIBILITY_PIXEL), shadowMap->GetShadowSrvIndex());
            pCommandList->SetGraphicsRootConstantBufferView(
                rootSignature->GetCbvIndex(5, D3D12_SHADER_VISIBILITY_PIXEL), shadowMap->GetShadowDataGpuAddress());

            // ノーマルマップ SRV（t3、未設定なら albedo）
            pSrvManager_->SetGraphicsRootDescriptorTable(
                rootSignature->GetSrvIndex(3, D3D12_SHADER_VISIBILITY_PIXEL), currentMaterial->GetNormalMapIndex());
        }

        if (reflect)
        {
            // 環境係数を有効化
            currentMaterial->SetEnvironmentCoefficients(1.0f);
        }
        else
        {
            currentMaterial->SetEnvironmentCoefficients(0.0f); // 環境係数を無効化
        }

        // マテリアル描画
        currentMaterial->Draw(color[materialIndex].GetColor(), lighting);

        // 描画コール（instanceCount>1 なら同じモデルをまとめて描くインスタンシング描画）
        pCommandList->DrawIndexedInstanced(
            currentMesh->GetIndexCount(), instanceCount, 0, vertexOffset, 0);
    }
}

void Model::DrawShadow(uint32_t instanceCount)
{
    ID3D12GraphicsCommandList *pCommandList = pModelCommon_->GetDxCommon()->GetCommandList().Get();

    for (size_t meshIndex = 0; meshIndex < meshes_.size(); ++meshIndex)
    {
        Mesh *currentMesh = meshes_[meshIndex].get();

        D3D12_INDEX_BUFFER_VIEW indexBufferView = currentMesh->GetIndexBufferView();
        pCommandList->IASetIndexBuffer(&indexBufferView);

        INT vertexOffset = 0;
        if (IsSkinned())
        {
            D3D12_VERTEX_BUFFER_VIEW vbv = pSkin_->GetOutputVertexBufferView();
            pCommandList->IASetVertexBuffers(0, 1, &vbv);
            vertexOffset = static_cast<INT>(pSkin_->GetMeshVertexOffset(meshIndex));
            skinOutputInVertexState_ = true;
        }
        else
        {
            D3D12_VERTEX_BUFFER_VIEW vbv = currentMesh->GetVertexBufferView();
            pCommandList->IASetVertexBuffers(0, 1, &vbv);
        }

        pCommandList->DrawIndexedInstanced(
            currentMesh->GetIndexCount(), instanceCount, 0, vertexOffset, 0);
    }
}

Model::ParsedFile Model::ParseFile(const std::string &directoryPath, const std::string &filename)
{
    ParsedFile parsed;
    ModelData &modelData = parsed.data;

    const bool isGltf = filename.ends_with(".gltf");
    const bool isObj = filename.ends_with(".obj");
    const std::string filePath = directoryPath + "/" + filename;

    // 解析前の更新時刻を記録
    std::error_code timeError;
    parsed.writeTime = std::filesystem::last_write_time(Utf8Path(filePath), timeError);
    parsed.hasWriteTime = !timeError;

    // 代わりのメッシュとマテリアルを設定
    auto makeDefault = [&parsed, &modelData]() {
        MeshData defaultMesh;
        MaterialData defaultMaterial;
        defaultMaterial.textureFilePath = "debug/white1x1.png";

        modelData.meshes.push_back(defaultMesh);
        modelData.materials.push_back(defaultMaterial);
        return std::move(parsed);
    };

    if (!isGltf && !isObj)
    {
        modelData.loadFailed = true;
        parsed.failHint = "対応している形式は .gltf と .obj だけです";
        return makeDefault();
    }

    // テクスチャのパスを images ルート基準に変換
    std::vector<std::string> rawTexturePaths;
    auto resolveTextures = [&]() {
        for (size_t i = 0; i < modelData.materials.size(); ++i)
        {
            const std::string &raw = i < rawTexturePaths.size() ? rawTexturePaths[i] : std::string();
            modelData.materials[i].textureFilePath = ResolveModelTexturePath(directoryPath, filename, raw);
        }
    };

    // obj は面の角ごとの頂点を共通化
    const uint32_t importFlags = aiProcess_Triangulate | aiProcess_FlipWindingOrder | aiProcess_FlipUVs |
                                 (isObj ? aiProcess_JoinIdenticalVertices : 0);

    // 前回の解析結果を使用
    if (ModelCache::LoadModel(filePath, importFlags, modelData, rawTexturePaths))
    {
        resolveTextures();
        return parsed;
    }

    Assimp::Importer importer;
    auto *recorder = new ModelCache::DependencyRecorder();
    importer.SetIOHandler(recorder);
    const aiScene *scene = importer.ReadFile(filePath.c_str(), importFlags);

    if (scene && scene->HasAnimations())
    {
        modelData.hasAnimations = true;
    }
    else
    {
        modelData.hasAnimations = false;
    }

    if (!scene)
    {
        // 読み込みの失敗（ファイルが無い・破損など）
        modelData.loadFailed = true;
        parsed.failReason = importer.GetErrorString();
        parsed.failHint = AssetReport::SuggestOtherRoot("models", filename);
        return makeDefault();
    }

    if (!scene->HasMeshes())
    {
        // メッシュが無い場合はデフォルトメッシュで代替
        Logger::Warn("Model has no meshes: \"" + filePath + "\". Using a default mesh instead.");
        return makeDefault();
    }

    // メッシュ配列のサイズを事前に確保
    modelData.meshes.resize(scene->mNumMeshes);

    // メッシュの処理
    for (uint32_t meshIndex = 0; meshIndex < scene->mNumMeshes; ++meshIndex)
    {
        aiMesh *pMesh = scene->mMeshes[meshIndex];
        assert(pMesh->HasNormals()); // 法線の無いメッシュは非対応

        if (pMesh->HasBones())
        {
            modelData.hasBones = true;
        }
        else
        {
            modelData.hasBones = false;
        }

        MeshData &currentMesh = modelData.meshes[meshIndex];
        currentMesh.vertices.resize(pMesh->mNumVertices);

        bool hasTexcoord = pMesh->HasTextureCoords(0); // Texcoordの有無を確認

        // 頂点データの処理
        for (uint32_t vertexIndex = 0; vertexIndex < pMesh->mNumVertices; ++vertexIndex)
        {
            aiVector3D &position = pMesh->mVertices[vertexIndex];
            aiVector3D &normal = pMesh->mNormals[vertexIndex];

            // 右手系→左手系変換
            currentMesh.vertices[vertexIndex].position = {-position.x, position.y, position.z, 1.0f};
            currentMesh.vertices[vertexIndex].normal = {-normal.x, normal.y, normal.z};

            if (hasTexcoord)
            {
                aiVector3D &texcoord = pMesh->mTextureCoords[0][vertexIndex];
                currentMesh.vertices[vertexIndex].texcoord = {texcoord.x, texcoord.y};
            }
            else
            {
                // Texcoord が無い場合は (0.0, 0.0) を代入
                currentMesh.vertices[vertexIndex].texcoord = {0.0f, 0.0f};
            }
        }

        // インデックスの処理
        currentMesh.indices.reserve(static_cast<size_t>(pMesh->mNumFaces) * 3);
        for (uint32_t faceIndex = 0; faceIndex < pMesh->mNumFaces; ++faceIndex)
        {
            aiFace &face = pMesh->mFaces[faceIndex];
            assert(face.mNumIndices == 3); // トライアングルのみ対応
            for (uint32_t element = 0; element < face.mNumIndices; ++element)
            {
                uint32_t vertexIndex = face.mIndices[element];
                currentMesh.indices.push_back(vertexIndex);
            }
        }

        // スキニング情報の処理（各メッシュごとに）
        for (uint32_t boneIndex = 0; boneIndex < pMesh->mNumBones; ++boneIndex)
        {
            aiBone *bone = pMesh->mBones[boneIndex];
            std::string jointName = bone->mName.C_Str();

            // キーを "メッシュインデックス:ジョイント名" にしてメッシュごとに独立管理
            std::string skinKey = std::to_string(meshIndex) + ":" + jointName;

            // キーが既に存在するか確認してから挿入
            bool isNewEntry = (modelData.skinClusterData.find(skinKey) == modelData.skinClusterData.end());
            JointWeightData &jointWeightData = modelData.skinClusterData[skinKey];

            // 新規エントリの場合のみ inverseBindPoseMatrix を計算
            if (isNewEntry)
            {
                aiMatrix4x4 bindPoseMatrixAssimp = bone->mOffsetMatrix.Inverse();
                aiVector3D scale, translate;
                aiQuaternion rotate;
                bindPoseMatrixAssimp.Decompose(scale, rotate, translate);

                Matrix4x4 bindPoseMatrix = MakeBoneMatrix(
                    {scale.x, scale.y, scale.z},
                    {rotate.x, -rotate.y, -rotate.z, rotate.w},
                    {-translate.x, translate.y, translate.z});

                jointWeightData.inverseBindPoseMatrix = Inverse(bindPoseMatrix);
            }

            // ウェイト情報の格納
            for (uint32_t weightIndex = 0; weightIndex < bone->mNumWeights; ++weightIndex)
            {
                uint32_t localVertexIndex = bone->mWeights[weightIndex].mVertexId;
                jointWeightData.vertexWeights.push_back({bone->mWeights[weightIndex].mWeight,
                                                         localVertexIndex,
                                                         meshIndex});
            }
        }

        // メッシュに関連するマテリアルインデックスを保存
        currentMesh.materialIndex = pMesh->mMaterialIndex;
    }

    // マテリアル配列のサイズを事前に確保
    modelData.materials.resize(scene->mNumMaterials);
    rawTexturePaths.resize(scene->mNumMaterials);

    // マテリアルの処理（すべてのマテリアルを処理）
    for (uint32_t materialIndex = 0; materialIndex < scene->mNumMaterials; ++materialIndex)
    {
        aiMaterial *material = scene->mMaterials[materialIndex];
        MaterialData &currentMaterial = modelData.materials[materialIndex];

        // ディフューズテクスチャのパスを取得（無い場合は空）
        if (material->GetTextureCount(aiTextureType_DIFFUSE) != 0)
        {
            aiString textureFilePath;
            material->GetTexture(aiTextureType_DIFFUSE, 0, &textureFilePath);
            rawTexturePaths[materialIndex] = textureFilePath.C_Str();
        }

        // その他のマテリアルプロパティの取得
        aiColor3D color(1.0f, 1.0f, 1.0f);
        material->Get(AI_MATKEY_COLOR_DIFFUSE, color);
        currentMaterial.color = {color.r, color.g, color.b, 1.0f};

        // スペキュラー色の取得
        aiColor3D specular(1.0f, 1.0f, 1.0f);
        material->Get(AI_MATKEY_COLOR_SPECULAR, specular);

        // 光沢度の取得
        float shininess = 32.0f;
        material->Get(AI_MATKEY_SHININESS, shininess);
        currentMaterial.shininess = shininess;

        // UV変換行列の初期化
        currentMaterial.uvTransform = MakeIdentity4x4();
    }

    if (modelData.materials.empty())
    {
        MaterialData defaultMaterial;
        defaultMaterial.color = {1.0f, 1.0f, 1.0f, 1.0f};
        defaultMaterial.shininess = 32.0f;
        defaultMaterial.uvTransform = MakeIdentity4x4();
        modelData.materials.push_back(defaultMaterial);
        rawTexturePaths.emplace_back();
    }

    modelData.rootNode = ReadNode(scene->mRootNode);

    // 解析結果を保存
    ModelCache::SaveModel(filePath, importFlags, recorder->GetPaths(), modelData, rawTexturePaths);
    resolveTextures();
    return parsed;
}

Node Model::ReadNode(aiNode *node)
{
    Node result;

    aiVector3D scale, translate;
    aiQuaternion rotate;
    node->mTransformation.Decompose(scale, rotate, translate);
    result.transform.scale = {scale.x, scale.y, scale.z};
    result.transform.rotate = {rotate.x, -rotate.y, -rotate.z, rotate.w};
    result.transform.translate = {-translate.x, translate.y, translate.z};

    result.localMatrix = MakeBoneMatrix(result.transform.scale, result.transform.rotate, result.transform.translate);

    result.name = node->mName.C_Str();          // node名を格納
    result.children.resize(node->mNumChildren); // 子供の数だけ確保
    for (uint32_t childIndex = 0; childIndex < node->mNumChildren; ++childIndex)
    {
        // 子ノードを再帰的に読み込み
        result.children[childIndex] = ReadNode(node->mChildren[childIndex]);
    }
    return result;
}
} // namespace Hagine
