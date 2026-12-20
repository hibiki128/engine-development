#include "ModelCache.h"
#include <asset/AssetCache.h>
#include <algorithm>

namespace Hagine {
namespace ModelCache {
namespace {

constexpr uint32_t kModelKind = 0x4C444F4D;     // "MODL"
constexpr uint32_t kAnimationKind = 0x4D494E41; // "ANIM"
constexpr uint32_t kModelVersion = 1;           // モデルの書式の版
constexpr uint32_t kAnimationVersion = 1;       // アニメーションの書式の版

/// <summary>
/// 書式の版と読み込み設定をまとめた値を作成
/// </summary>
uint64_t MakeVariant(uint32_t version, uint32_t flags)
{
    return (static_cast<uint64_t>(version) << 32) | flags;
}

/// <summary>
/// 参照したファイルの現在の状態を取得
/// </summary>
std::vector<AssetCache::Dependency> CaptureAll(const std::vector<std::string> &paths)
{
    std::vector<AssetCache::Dependency> dependencies;
    dependencies.reserve(paths.size());
    for (const std::string &path : paths)
    {
        dependencies.push_back(AssetCache::Capture(path));
    }
    return dependencies;
}

/// <summary>
/// ノードを再帰的に書き込み
/// </summary>
void WriteNode(AssetCache::Writer &writer, const Node &node)
{
    writer.Pod(node.transform);
    writer.Pod(node.localMatrix);
    writer.String(node.name);
    writer.Pod(static_cast<uint32_t>(node.children.size()));
    for (const Node &child : node.children)
    {
        WriteNode(writer, child);
    }
}

/// <summary>
/// ノードを再帰的に読み込み
/// </summary>
bool ReadNode(AssetCache::Reader &reader, Node &node)
{
    uint32_t childCount = 0;
    if (!reader.Pod(node.transform) || !reader.Pod(node.localMatrix) || !reader.String(node.name) || !reader.Pod(childCount))
    {
        return false;
    }
    node.children.resize(childCount);
    for (Node &child : node.children)
    {
        if (!ReadNode(reader, child))
        {
            return false;
        }
    }
    return true;
}

} // namespace

bool DependencyRecorder::Exists(const char *pFile) const
{
    Record(pFile);
    return DefaultIOSystem::Exists(pFile);
}

Assimp::IOStream *DependencyRecorder::Open(const char *pFile, const char *pMode)
{
    Record(pFile);
    return DefaultIOSystem::Open(pFile, pMode);
}

void DependencyRecorder::Record(const char *pFile) const
{
    if (!pFile)
    {
        return;
    }
    const std::string path = pFile;
    if (std::find(paths_.begin(), paths_.end(), path) == paths_.end())
    {
        paths_.push_back(path);
    }
}

bool LoadModel(const std::string &filePath, uint32_t importFlags, ModelData &outData, std::vector<std::string> &outRawTexturePaths)
{
    AssetCache::Reader reader;
    if (!reader.Open(AssetCache::PathFor("models", filePath), kModelKind, MakeVariant(kModelVersion, importFlags)))
    {
        return false;
    }

    ModelData data;
    std::vector<std::string> rawTexturePaths;
    uint32_t meshCount = 0;
    if (!reader.Pod(data.hasBones) || !reader.Pod(data.hasAnimations) || !reader.Pod(meshCount))
    {
        return false;
    }

    // メッシュ
    data.meshes.resize(meshCount);
    for (MeshData &mesh : data.meshes)
    {
        if (!reader.PodVector(mesh.vertices) || !reader.PodVector(mesh.indices) || !reader.Pod(mesh.materialIndex))
        {
            return false;
        }
    }

    // マテリアル
    uint32_t materialCount = 0;
    if (!reader.Pod(materialCount))
    {
        return false;
    }
    data.materials.resize(materialCount);
    rawTexturePaths.resize(materialCount);
    for (uint32_t i = 0; i < materialCount; ++i)
    {
        MaterialData &material = data.materials[i];
        if (!reader.String(rawTexturePaths[i]) || !reader.Pod(material.color) || !reader.Pod(material.shininess))
        {
            return false;
        }
    }

    // スキンクラスター
    uint32_t skinCount = 0;
    if (!reader.Pod(skinCount))
    {
        return false;
    }
    for (uint32_t i = 0; i < skinCount; ++i)
    {
        std::string key;
        JointWeightData weight;
        if (!reader.String(key) || !reader.Pod(weight.inverseBindPoseMatrix) || !reader.PodVector(weight.vertexWeights))
        {
            return false;
        }
        data.skinClusterData.emplace(std::move(key), std::move(weight));
    }

    // ノード
    if (!ReadNode(reader, data.rootNode) || !reader.AtEnd())
    {
        return false;
    }

    outData = std::move(data);
    outRawTexturePaths = std::move(rawTexturePaths);
    return true;
}

void SaveModel(const std::string &filePath, uint32_t importFlags, const std::vector<std::string> &dependencyPaths,
               const ModelData &data, const std::vector<std::string> &rawTexturePaths)
{
    AssetCache::Writer writer;
    writer.Pod(data.hasBones);
    writer.Pod(data.hasAnimations);

    // メッシュ
    writer.Pod(static_cast<uint32_t>(data.meshes.size()));
    for (const MeshData &mesh : data.meshes)
    {
        writer.PodVector(mesh.vertices);
        writer.PodVector(mesh.indices);
        writer.Pod(mesh.materialIndex);
    }

    // マテリアル
    writer.Pod(static_cast<uint32_t>(data.materials.size()));
    for (size_t i = 0; i < data.materials.size(); ++i)
    {
        writer.String(i < rawTexturePaths.size() ? rawTexturePaths[i] : std::string());
        writer.Pod(data.materials[i].color);
        writer.Pod(data.materials[i].shininess);
    }

    // スキンクラスター
    writer.Pod(static_cast<uint32_t>(data.skinClusterData.size()));
    for (const auto &[key, weight] : data.skinClusterData)
    {
        writer.String(key);
        writer.Pod(weight.inverseBindPoseMatrix);
        writer.PodVector(weight.vertexWeights);
    }

    // ノード
    WriteNode(writer, data.rootNode);

    writer.Save(AssetCache::PathFor("models", filePath), kModelKind, MakeVariant(kModelVersion, importFlags), CaptureAll(dependencyPaths));
}

bool LoadAnimation(const std::string &filePath, Animation &outAnimation)
{
    AssetCache::Reader reader;
    if (!reader.Open(AssetCache::PathFor("animations", filePath), kAnimationKind, MakeVariant(kAnimationVersion, 0)))
    {
        return false;
    }

    Animation animation;
    uint32_t nodeCount = 0;
    if (!reader.Pod(animation.duration) || !reader.Pod(nodeCount))
    {
        return false;
    }
    for (uint32_t i = 0; i < nodeCount; ++i)
    {
        std::string name;
        NodeAnimation nodeAnimation;
        if (!reader.String(name) || !reader.PodVector(nodeAnimation.translate) ||
            !reader.PodVector(nodeAnimation.rotate) || !reader.PodVector(nodeAnimation.scale))
        {
            return false;
        }
        animation.nodeAnimations.emplace(std::move(name), std::move(nodeAnimation));
    }
    if (!reader.AtEnd())
    {
        return false;
    }

    outAnimation = std::move(animation);
    return true;
}

void SaveAnimation(const std::string &filePath, const std::vector<std::string> &dependencyPaths, const Animation &animation)
{
    AssetCache::Writer writer;
    writer.Pod(animation.duration);
    writer.Pod(static_cast<uint32_t>(animation.nodeAnimations.size()));
    for (const auto &[name, nodeAnimation] : animation.nodeAnimations)
    {
        writer.String(name);
        writer.PodVector(nodeAnimation.translate);
        writer.PodVector(nodeAnimation.rotate);
        writer.PodVector(nodeAnimation.scale);
    }
    writer.Save(AssetCache::PathFor("animations", filePath), kAnimationKind, MakeVariant(kAnimationVersion, 0), CaptureAll(dependencyPaths));
}

} // namespace ModelCache
} // namespace Hagine
