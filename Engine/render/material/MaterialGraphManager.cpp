#include "MaterialGraphManager.h"
#include <DirectXCommon.h>
#include <algorithm>
#include <asset/AssetPath.h>
#include <debug/log/Logger.h>
#include <filesystem>
#include <frame/Frame.h>
#include <fstream>
#include <graphics/srv/SrvManager.h>
#include <graphics/texture/TextureManager.h>
#include <string/StringUtility.h>

namespace Hagine {

namespace {
constexpr const char *kFolder = "MaterialGraph";

/// <summary>
/// UTF-8 のパスをファイルシステムのパスにする
/// </summary>
std::filesystem::path ToPath(const std::string &utf8)
{
    return std::filesystem::path(StringUtility::ConvertString(utf8));
}
} // namespace

MaterialGraphManager *MaterialGraphManager::GetInstance()
{
    static MaterialGraphManager instance;
    return &instance;
}

std::string MaterialGraphManager::FilePath(const std::string &name)
{
    return AssetPath::Json(kFolder) + "/" + name + ".json";
}

MaterialGraphManager::Entry *MaterialGraphManager::Get(const std::string &name)
{
    if (name.empty())
    {
        return nullptr;
    }
    if (auto it = entries_.find(name); it != entries_.end())
    {
        return it->second.get();
    }

    std::ifstream file(ToPath(FilePath(name)));
    if (!file)
    {
        return nullptr;
    }
    const json root = json::parse(file, nullptr, false);
    if (root.is_discarded())
    {
        Logger::Error("[MaterialGraph] 読み込めませんでした: " + FilePath(name));
        return nullptr;
    }

    auto entry = std::make_unique<Entry>();
    entry->name = name;
    entry->graph.FromJson(root);
    Entry *pEntry = entry.get();
    entries_[name] = std::move(entry);
    Compile(*pEntry);
    return pEntry;
}

MaterialGraphManager::Entry *MaterialGraphManager::CreateNew(const std::string &name)
{
    if (name.empty() || entries_.contains(name) || std::filesystem::exists(ToPath(FilePath(name))))
    {
        return nullptr;
    }
    auto entry = std::make_unique<Entry>();
    entry->name = name;
    entry->graph.MakeDefault();
    entry->modified = true;
    Entry *pEntry = entry.get();
    entries_[name] = std::move(entry);
    Compile(*pEntry);
    return pEntry;
}

void MaterialGraphManager::Compile(Entry &entry)
{
    MaterialGraphLayout layout;
    std::string source;
    std::string error;
    if (!entry.graph.GenerateHlsl(source, layout, error))
    {
        entry.error = error;
        return;
    }
    entry.source = source;

    // #include の基準は Object3d.PS と同じフォルダ
    PipelineManager *pPipelineManager = PipelineManager::GetInstance();
    const std::wstring virtualPath = pPipelineManager->GetShaderRoot() + L"shaders/Object/MaterialGraph_" +
                                     StringUtility::ConvertString(entry.name) + L".PS.hlsl";
    std::unique_ptr<CustomObjectPipeline> pipeline = pPipelineManager->CreateCustomObjectPipeline(source, virtualPath, error);
    if (!pipeline)
    {
        entry.error = error;
        Logger::Warn("[MaterialGraph] コンパイルできませんでした: " + entry.name + "\n" + error);
        return;
    }

    // 前のパイプラインは GPU が使い終わってから手放す
    Retire(std::move(entry.pipeline));
    entry.pipeline = std::move(pipeline);
    entry.layout = std::move(layout);
    entry.error.clear();
}

bool MaterialGraphManager::Save(const std::string &name)
{
    auto it = entries_.find(name);
    if (it == entries_.end())
    {
        return false;
    }
    std::error_code errorCode;
    std::filesystem::create_directories(ToPath(AssetPath::Json(kFolder)), errorCode);
    std::ofstream file(ToPath(FilePath(name)));
    if (!file)
    {
        Logger::Error("[MaterialGraph] 保存できませんでした: " + FilePath(name));
        return false;
    }
    file << it->second->graph.ToJson().dump(4);
    it->second->modified = false;
    return true;
}

std::vector<std::string> MaterialGraphManager::ListFiles() const
{
    std::vector<std::string> names;
    std::error_code errorCode;
    const std::filesystem::path folder = ToPath(AssetPath::Json(kFolder));
    if (std::filesystem::exists(folder, errorCode))
    {
        for (const auto &file : std::filesystem::directory_iterator(folder, errorCode))
        {
            if (file.path().extension() == ".json")
            {
                names.push_back(StringUtility::ConvertString(file.path().stem().wstring()));
            }
        }
    }
    // まだ保存していないもの
    for (const auto &[name, entry] : entries_)
    {
        if (std::find(names.begin(), names.end(), name) == names.end())
        {
            names.push_back(name);
        }
    }
    std::sort(names.begin(), names.end());
    return names;
}

void MaterialGraphManager::BeginFrame()
{
    time_ += Frame::UnscaledDeltaTime();
    for (RetiredEntry &entry : retired_)
    {
        --entry.framesLeft;
    }
    std::erase_if(retired_, [](const RetiredEntry &entry) { return entry.framesLeft <= 0; });
}

void MaterialGraphManager::Finalize()
{
    entries_.clear();
    retired_.clear();
}

// -------------------------------------------------------
// オブジェクト1つぶん
// -------------------------------------------------------

MaterialGraphInstance::MaterialGraphInstance(const std::string &graphName)
    : graphName_(graphName)
{
    pEntry_ = MaterialGraphManager::GetInstance()->Get(graphName);
    constantBuffer_.Create(sizeof(MaterialGraphParamsGPU));
    pData_ = constantBuffer_.GetData<MaterialGraphParamsGPU>();
    *pData_ = MaterialGraphParamsGPU{};
}

MaterialGraphInstance::~MaterialGraphInstance()
{
    if (constantBuffer_.IsCreated())
    {
        pData_ = nullptr;
        for (uint32_t frame = 0; frame < FrameUploadBuffer::kFrameCount; ++frame)
        {
            MaterialGraphManager::GetInstance()->Retire(Microsoft::WRL::ComPtr<ID3D12Resource>(constantBuffer_.GetResource(frame)));
        }
    }
}

bool MaterialGraphInstance::IsReady() const
{
    return pEntry_ && pEntry_->pipeline;
}

void MaterialGraphInstance::BindPipeline(BlendMode blendMode) const
{
    PipelineManager::GetInstance()->SetCustomObjectPipeline(*pEntry_->pipeline, blendMode);
}

void MaterialGraphInstance::BindResources()
{
    const MaterialGraph &graph = pEntry_->graph;
    const MaterialGraphLayout &layout = pEntry_->layout;

    // 値を写す（パラメータはこのオブジェクトの値を優先）
    pData_->settings = {graph.GetSettings().lighting ? 1.0f : 0.0f, graph.GetSettings().alphaClip, 0.0f, 0.0f};
    pData_->time = {MaterialGraphManager::GetInstance()->GetTime(), 0.0f, 0.0f, 0.0f};
    const size_t count = (std::min)(layout.values.size(), static_cast<size_t>(MaterialGraph::kMaxValues));
    for (size_t i = 0; i < count; ++i)
    {
        pData_->values[i] = graph.GetSlotValue(layout.values[i]);
    }
    for (size_t i = 0; i < layout.paramNames.size(); ++i)
    {
        if (auto it = overrides_.find(layout.paramNames[i]); it != overrides_.end())
        {
            pData_->values[layout.paramSlots[i]] = it->second;
        }
    }

    ID3D12GraphicsCommandList *pCommandList = DirectXCommon::GetInstance()->GetCommandList().Get();
    const ShaderRootSignature *pRootSignature = PipelineManager::GetInstance()->GetCurrentRootSignature();
    if (!pRootSignature)
    {
        return;
    }
    const UINT cbvIndex = pRootSignature->GetCbvIndex(7, D3D12_SHADER_VISIBILITY_PIXEL);
    if (cbvIndex != UINT_MAX)
    {
        pCommandList->SetGraphicsRootConstantBufferView(cbvIndex, constantBuffer_.Commit());
    }

    // テクスチャ（t8〜）
    TextureManager *pTextureManager = TextureManager::GetInstance();
    for (size_t i = 0; i < layout.textureNodes.size(); ++i)
    {
        const UINT srvIndex = pRootSignature->GetSrvIndex(MaterialGraph::kFirstTextureRegister + static_cast<UINT>(i), D3D12_SHADER_VISIBILITY_PIXEL);
        if (srvIndex == UINT_MAX)
        {
            continue;
        }
        const MaterialNode *pNode = graph.FindNode(layout.textureNodes[i]);
        const std::string path = (pNode && !pNode->texture.empty()) ? pNode->texture : std::string("debug/white1x1.png");
        pTextureManager->LoadTexture(path);
        SrvManager::GetInstance()->SetGraphicsRootDescriptorTable(srvIndex, pTextureManager->GetTextureIndexByFilePath(path));
    }
}

} // namespace Hagine
