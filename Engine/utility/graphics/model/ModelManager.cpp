#include "ModelManager.h"
#include <asset/AssetPath.h>
#include "utility/debug/imgui/widget/ImGuiNotification.h"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <debug/log/Logger.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <graphics/texture/TextureManager.h>
#include <parallel/ParallelFor.h>
#include <render/raytracing/RaytracingScene.h>
#include <chrono>
#include <format>
#include <sstream>

namespace Hagine {
std::string ModelManager::LoadModel(const std::string &filePath)
{
    return AddFileModel(filePath, nullptr);
}

std::string ModelManager::AddFileModel(const std::string &filePath, Model::ParsedFile *parsed)
{
    // gltf は呼ぶたびに別の実体を生成
    const bool isGltf = filePath.ends_with(".gltf");

    // 読み込み済みならそのキーを返す
    if (!isGltf && models_.contains(filePath))
    {
        return filePath;
    }

    // モデルを生成して読み込み
    std::unique_ptr<Model> model = std::make_unique<Model>();
    model->Initialize(pModelCommon_);
    if (parsed)
    {
        model->CreateModelFromParsed(AssetPath::ModelsRoot(filePath), filePath, std::move(*parsed));
    }
    else
    {
        model->CreateModel(AssetPath::ModelsRoot(filePath), filePath);
    }
    model->SetSrv(pSrvManager_);
    if (!model->IsLoadFailed())
    {
        ImGuiNotification::Post("モデルを読み込みました: " + filePath, {0.2f, 0.8f, 0.8f, 1.0f});
    }

    const std::string key = isGltf ? filePath + "_" + std::to_string(gltfInstanceIndex_++) : filePath;
    models_.insert(std::make_pair(key, std::move(model)));
    return key;
}

int ModelManager::LoadAllModels(const std::string &folder)
{
    namespace fs = std::filesystem;
    using Clock = std::chrono::steady_clock;
    const Clock::time_point startTime = Clock::now();

    // UTF-8 の文字列とパスの相互変換
    auto toPath = [](const std::string &utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); };
    auto toUtf8 = [](const fs::path &path) {
        const std::u8string text = path.generic_u8string();
        return std::string(text.begin(), text.end());
    };

    // 探すフォルダ（debug から始まればエンジン側）
    const fs::path baseDir = toPath(AssetPath::ModelsRoot(folder));
    const fs::path searchDir = folder.empty() ? baseDir : baseDir / toPath(folder);
    std::error_code error;
    if (!fs::is_directory(searchDir, error))
    {
        Logger::Warn("[ModelManager] フォルダが見つかりません: " + toUtf8(searchDir));
        return 0;
    }

    // 読み込むモデルの一覧を作成
    struct Job
    {
        std::string filePath;      // models ルートからの相対パス
        bool needsParse = false;   // ファイルの解析が必要か（共有の読み込み結果が無いか）
        Model::ParsedFile parsed;  // 解析結果
    };
    std::vector<Job> jobs;
    for (fs::recursive_directory_iterator it(searchDir, fs::directory_options::skip_permission_denied, error), end;
         !error && it != end; it.increment(error))
    {
        if (!it->is_regular_file(error))
        {
            continue;
        }

        // 対応形式（.obj・.gltf）だけ
        std::string extension = it->path().extension().string();
        std::transform(extension.begin(), extension.end(), extension.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        const bool isGltf = extension == ".gltf";
        if (!isGltf && extension != ".obj")
        {
            continue;
        }

        // models ルートからの相対パス
        const std::string filePath = toUtf8(it->path().lexically_relative(baseDir));

        // 読み込み済みは飛ばす（gltf は1ファイル1体を保持）
        if (isGltf ? preloadedGltfFiles_.contains(filePath) : models_.contains(filePath))
        {
            continue;
        }
        if (isGltf)
        {
            preloadedGltfFiles_.insert(filePath);
        }

        Job job;
        job.filePath = filePath;
        job.needsParse = !Model::HasSharedSource(AssetPath::ModelsRoot(filePath), filePath);
        jobs.push_back(std::move(job));
    }

    // ファイルの解析を並列で実行
    ParallelFor(jobs.size(), [&jobs](size_t index) {
        Job &job = jobs[index];
        if (job.needsParse)
        {
            job.parsed = Model::ParseFile(AssetPath::ModelsRoot(job.filePath), job.filePath);
        }
    });
    const Clock::time_point parsedTime = Clock::now();

    // GPU バッファの作成と登録、マテリアルのテクスチャを収集
    int loadedCount = 0;
    std::vector<std::string> texturePaths;
    {
        // 1件ずつの通知を抑制
        ImGuiNotification::ScopedMute mute;

        for (Job &job : jobs)
        {
            const Model *model = FindModelByKey(AddFileModel(job.filePath, job.needsParse ? &job.parsed : nullptr));
            if (!model || model->IsLoadFailed())
            {
                continue;
            }
            ++loadedCount;

            for (const MaterialData &material : model->GetModelData().materials)
            {
                if (!material.textureFilePath.empty())
                {
                    texturePaths.push_back(material.textureFilePath);
                }
                if (!material.normalMapFilePath.empty())
                {
                    texturePaths.push_back(material.normalMapFilePath);
                }
            }
        }
    }
    const Clock::time_point createdTime = Clock::now();

    // テクスチャをまとめて読み込み
    TextureManager::BatchLoadResult textureResult;
    {
        ImGuiNotification::ScopedMute mute;
        textureResult = TextureManager::GetInstance()->LoadTextures(texturePaths);
    }
    const Clock::time_point endTime = Clock::now();

    // まとめて通知
    const std::string message = "モデルを " + std::to_string(loadedCount) + " 個読み込みました: " + toUtf8(searchDir);
    ImGuiNotification::Post(message, {0.2f, 0.8f, 0.8f, 1.0f});
    Logger::Info("[ModelManager] " + message);

    // 読み込み時間の内訳
    auto toMilliseconds = [](Clock::duration duration) {
        return static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(duration).count());
    };
    Logger::Info(std::format("[ModelManager] 読み込み時間 合計 {} ms（解析 {} ms / GPU 登録 {} ms / テクスチャ {} ms: "
                             "ファイル {:.0f} ms・展開 {:.0f} ms・GPU 登録 {:.0f} ms、新規 {} 枚（うちキャッシュ {} 枚）・中身が同じで共有 {} 枚）",
                             toMilliseconds(endTime - startTime), toMilliseconds(parsedTime - startTime),
                             toMilliseconds(createdTime - parsedTime), toMilliseconds(endTime - createdTime),
                             textureResult.readMilliseconds, textureResult.decodeMilliseconds, textureResult.uploadMilliseconds,
                             textureResult.loaded, textureResult.cached, textureResult.shared));
    return loadedCount;
}

std::string ModelManager::CreatePrimitiveModel(PrimitiveType type, std::string texPath)
{
    // 同じ形は実体を共有
    const std::string key = MakePrimitiveKey(type);
    if (models_.find(key) != models_.end())
    {
        return key;
    }

    std::unique_ptr<Model> model = std::make_unique<Model>();
    model->Initialize(pModelCommon_);
    model->CreatePrimitiveModel(type, texPath);
    model->SetSrv(pSrvManager_);
    models_.insert(std::make_pair(key, std::move(model)));
    ImGuiNotification::Post("プリミティブモデルを作成しました: " + key, {0.4f, 0.8f, 1.0f, 1.0f});
    return key;
}

std::string ModelManager::CreatePrimitiveModel(PrimitiveType type, std::string texPath, const PrimitiveParams &params)
{
    // 同じ形は実体を共有
    const std::string key = MakePrimitiveKey(type, params);
    if (models_.find(key) != models_.end())
    {
        return key;
    }

    // 通知は出さない
    std::unique_ptr<Model> model = std::make_unique<Model>();
    model->Initialize(pModelCommon_);
    model->CreatePrimitiveModel(type, texPath, params);
    model->SetSrv(pSrvManager_);
    models_.insert(std::make_pair(key, std::move(model)));
    return key;
}

std::string ModelManager::MakePrimitiveKey(PrimitiveType type)
{
    // 「.」は含めない（LoadModel の拡張子判定と区別）
    return "PrimitiveModel_" + std::to_string(static_cast<int>(type));
}

std::string ModelManager::MakePrimitiveKey(PrimitiveType type, const PrimitiveParams &params)
{
    // 形が変わる値だけをキーに混ぜる（小数はビット列）
    auto bits = [](float value) {
        uint32_t raw = 0;
        std::memcpy(&raw, &value, sizeof(raw));
        return std::to_string(raw);
    };
    return "PrimitiveParamModel_" + std::to_string(static_cast<int>(type)) + "_" +
           std::to_string(params.divide) + "_" + std::to_string(params.heightDivide) + "_" +
           bits(params.ringOuterRadius) + "_" + bits(params.ringInnerRadius) + "_" +
           // 岩の種とノイズ設定
           std::to_string(params.rockSeed) + "_" + bits(params.rockNoiseScale) + "_" +
           bits(params.rockNoiseAmount) + "_" + std::to_string(params.rockOctaves) + "_" +
           bits(params.rockFlattenY);
}

std::string ModelManager::CreateDynamicModel(uint32_t vertexCapacity, uint32_t indexCapacity)
{
    std::unique_ptr<Model> model = std::make_unique<Model>();
    model->Initialize(pModelCommon_);
    model->CreateDynamicModel(vertexCapacity, indexCapacity);
    model->SetSrv(pSrvManager_);
    // 通知は出さない
    static int dynamicModelIndex = 0;
    std::string uniqueKey = "DynamicModel_" + std::to_string(dynamicModelIndex++);
    models_.insert(std::make_pair(uniqueKey, std::move(model)));
    return uniqueKey;
}

std::string ModelManager::CreateGpuWritableModel(uint32_t maxVertexCount)
{
    std::unique_ptr<Model> model = std::make_unique<Model>();
    model->Initialize(pModelCommon_);
    model->CreateGpuWritableModel(maxVertexCount);
    model->SetSrv(pSrvManager_);
    // 通知は出さない
    static int gpuModelIndex = 0;
    std::string uniqueKey = "GpuWritableModel_" + std::to_string(gpuModelIndex++);
    models_.insert(std::make_pair(uniqueKey, std::move(model)));
    return uniqueKey;
}

void ModelManager::RemoveModel(const std::string &key)
{
    auto it = models_.find(key);
    if (it == models_.end())
    {
        return;
    }

    // 一覧から外し、実体は GPU が使い終わるまで保持
    pendingRelease_.push_back({std::move(it->second), kReleaseDelayFrames});
    models_.erase(it);
}

void ModelManager::ForgetModelFile(const std::string &filePath)
{
    Model::ForgetSharedSource(filePath);

    // 古い実体は破棄せず別のキーへ退避
    auto it = models_.find(filePath);
    if (it == models_.end())
    {
        return;
    }
    static int staleIndex = 0;
    std::unique_ptr<Model> stale = std::move(it->second);
    models_.erase(it);
    models_.emplace(filePath + "#stale" + std::to_string(staleIndex++), std::move(stale));
}

void ModelManager::Update()
{
    for (auto it = pendingRelease_.begin(); it != pendingRelease_.end();)
    {
        if (--it->framesLeft > 0)
        {
            ++it;
            continue;
        }

        // レイトレの BLAS から外してから破棄
        RaytracingScene::GetInstance()->OnModelDestroyed(it->model.get());
        it = pendingRelease_.erase(it);
    }
}

Model *ModelManager::FindModelByKey(const std::string &key) const
{
    // キーの完全一致で検索
    auto it = models_.find(key);
    return (it == models_.end()) ? nullptr : it->second.get();
}

void ModelManager::Initialize(SrvManager *pSrvManager, ModelCommon *modelCommon)
{
    pModelCommon_ = modelCommon;
    pSrvManager_ = pSrvManager;
}

void ModelManager::Finalize()
{
    models_.clear();
    pendingRelease_.clear();
    preloadedGltfFiles_.clear();
}
} // namespace Hagine
