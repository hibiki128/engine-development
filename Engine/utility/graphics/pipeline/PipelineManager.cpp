#include "PipelineManager.h"
#include "ComputePipelineManager.h"
#include <debug/log/Logger.h>
#include <d3dx12.h>

// パイプラインとルートシグネチャのキャッシュ・共通設定（個々の PSO 生成は PipelineManagerXxx.cpp）
namespace Hagine {
void PipelineManager::Finalize()
{
    drawStates_.clear();
    pCurrentRootSignature_ = nullptr;
    pipelines_.clear();
    rootSignatures_.clear();
    reflectedRootSignatures_.clear();
}

const ShaderRootSignature *PipelineManager::GetReflectedRootSignature(PipelineType type, ShaderMode shaderMode) const
{
    auto it = reflectedRootSignatures_.find(MakeRootSignatureKey(type, shaderMode));
    return (it != reflectedRootSignatures_.end()) ? &it->second : nullptr;
}

Microsoft::WRL::ComPtr<ID3D12RootSignature> PipelineManager::BuildReflectedRootSignature(
    PipelineType type, ShaderMode shaderMode,
    const std::vector<ShaderStageFile> &shaders,
    const ShaderRootSignature::BuildOptions &options)
{
    const uint32_t key = MakeRootSignatureKey(type, shaderMode);
    const std::string name = std::format("RootSignature_{}_{}", static_cast<int>(type), static_cast<int>(shaderMode));

    // 全ステージをコンパイルしてリフレクションを収集
    std::vector<ID3D12ShaderReflection *> reflections;
    std::vector<IDxcBlob *> blobs;
    std::vector<ShaderRootSignature::StageReflection> stages;
    reflections.reserve(shaders.size());
    blobs.reserve(shaders.size());
    stages.reserve(shaders.size());

    for (const ShaderStageFile &shader : shaders)
    {
        ID3D12ShaderReflection *pReflection = nullptr;
        IDxcBlob *pBlob = pDxCommon_->CompileShaderWithReflection(shader.path, shader.profile, &pReflection);
        blobs.push_back(pBlob);
        reflections.push_back(pReflection);
        if (pReflection)
        {
            stages.push_back({pReflection, shader.visibility});
        }
    }

    ShaderRootSignature reflected;
    const bool ok = reflected.Build(pDxCommon_, stages, options, name);

    // リフレクションとバイナリを解放
    for (ID3D12ShaderReflection *pReflection : reflections)
    {
        if (pReflection)
        {
            pReflection->Release();
        }
    }
    for (IDxcBlob *pBlob : blobs)
    {
        if (pBlob)
        {
            pBlob->Release();
        }
    }

    if (!ok)
    {
        Logger::Error("PipelineManager: リフレクションからのルートシグネチャ生成に失敗: " + name);
        return nullptr;
    }

    // レジスタとルートパラメータ番号の対応を出力
    Logger::Info("RootSignature[" + name + "] " + reflected.DescribeLayout());

    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature = reflected.Get();
    reflectedRootSignatures_[key] = std::move(reflected);
    return rootSignature;
}

void PipelineManager::AliasReflectedRootSignature(PipelineType from, PipelineType to)
{
    auto it = reflectedRootSignatures_.find(MakeRootSignatureKey(from, ShaderMode::None));
    if (it == reflectedRootSignatures_.end())
    {
        return;
    }
    reflectedRootSignatures_[MakeRootSignatureKey(to, ShaderMode::None)] = it->second;
}

IDxcBlob *PipelineManager::CompileVertexShaderWithLayout(const std::wstring &path, ShaderInputLayout &outLayout)
{
    ID3D12ShaderReflection *pReflection = nullptr;
    IDxcBlob *pBlob = pDxCommon_->CompileShaderWithReflection(path, L"vs_6_0", &pReflection);
    if (pReflection)
    {
        outLayout.BuildFromReflection(pReflection, StringUtility::ConvertString(path));
        pReflection->Release();
    }
    return pBlob;
}

void PipelineManager::Initialize(DirectXCommon *pDxCommon)
{
    pDxCommon_ = pDxCommon;

    CreateAllPipelines();
}

void PipelineManager::Reload()
{
    Finalize();
    CreateAllPipelines();
}

Microsoft::WRL::ComPtr<ID3D12PipelineState> PipelineManager::GetPipeline(PipelineType type, BlendMode blendMode, ShaderMode shaderMode)
{
    auto it = pipelines_.find(MakePipelineKey(type, blendMode, shaderMode));
    if (it == pipelines_.end())
    {
        // 未登録の場合は Standard/Normal/None を返却
        assert(false && "指定されたパイプラインが存在しません");
        return pipelines_[MakePipelineKey(PipelineType::Standard, BlendMode::Normal, ShaderMode::None)];
    }
    return it->second;
}

Microsoft::WRL::ComPtr<ID3D12RootSignature> PipelineManager::GetRootSignature(PipelineType type, ShaderMode shaderMode)
{
    auto it = rootSignatures_.find(MakeRootSignatureKey(type, shaderMode));
    if (it == rootSignatures_.end())
    {
        // 未登録の場合は Standard/None を返却
        assert(false && "指定されたルートシグネチャが存在しません");
        return rootSignatures_[MakeRootSignatureKey(PipelineType::Standard, ShaderMode::None)];
    }
    return it->second;
}

void PipelineManager::DrawCommonSetting(PipelineType type, BlendMode blendMode, ShaderMode shaderMode)
{
    // パイプライン・ルートシグネチャ・リフレクション情報の組を取得
    const uint32_t key = MakePipelineKey(type, blendMode, shaderMode);
    auto it = drawStates_.find(key);
    if (it == drawStates_.end())
    {
        DrawState state;
        state.pPipeline = GetPipeline(type, blendMode, shaderMode).Get();
        state.pRootSignature = GetRootSignature(type, shaderMode).Get();
        state.pReflected = GetReflectedRootSignature(type, shaderMode);
        it = drawStates_.emplace(key, state).first;
    }
    const DrawState &state = it->second;

    // パイプラインとルートシグネチャを設定
    ID3D12GraphicsCommandList *pCommandList = pDxCommon_->GetCommandList().Get();
    pCommandList->SetPipelineState(state.pPipeline);
    pCommandList->SetGraphicsRootSignature(state.pRootSignature);
    pCurrentRootSignature_ = state.pReflected;
    if (type == PipelineType::Line3d)
    {
        pCommandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_LINELIST);
    }
    else
    {
        pCommandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    }
}

// キーの生成
uint32_t PipelineManager::MakePipelineKey(PipelineType type, BlendMode blendMode, ShaderMode shaderMode) const
{
    return (static_cast<uint32_t>(type) << 16) | (static_cast<uint32_t>(blendMode) << 8) | static_cast<uint32_t>(shaderMode);
}

uint32_t PipelineManager::MakeRootSignatureKey(PipelineType type, ShaderMode shaderMode) const
{
    return (static_cast<uint32_t>(type) << 16) | static_cast<uint32_t>(shaderMode);
}

Microsoft::WRL::ComPtr<ID3D12PipelineState> PipelineManager::CreateFullScreenPostEffectPipeline(const std::wstring &psPath, Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature, DXGI_FORMAT rtvFormat)
{
    IDxcBlob *vs = pDxCommon_->CompileShader(shaderPath + L"shaders/OffScreen/FullScreen.VS.hlsl", L"vs_6_0");
    IDxcBlob *ps = pDxCommon_->CompileShader(psPath.c_str(), L"ps_6_0");

    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc{};
    desc.pRootSignature = rootSignature.Get();
    desc.InputLayout = {nullptr, 0};
    desc.VS = {vs->GetBufferPointer(), vs->GetBufferSize()};
    desc.PS = {ps->GetBufferPointer(), ps->GetBufferSize()};
    desc.BlendState = CD3DX12_BLEND_DESC(D3D12_DEFAULT);
    desc.RasterizerState = CD3DX12_RASTERIZER_DESC(D3D12_DEFAULT);
    desc.DepthStencilState = CD3DX12_DEPTH_STENCIL_DESC(D3D12_DEFAULT);
    desc.DepthStencilState.DepthEnable = FALSE;
    desc.DepthStencilState.StencilEnable = FALSE;
    desc.NumRenderTargets = 1;
    // 書き込み先のフォーマット
    desc.RTVFormats[0] = rtvFormat;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.SampleDesc.Count = 1;
    desc.SampleMask = D3D12_DEFAULT_SAMPLE_MASK;

    Microsoft::WRL::ComPtr<ID3D12PipelineState> pipelineState;
    HRESULT hr = pDxCommon_->GetDevice()->CreateGraphicsPipelineState(&desc, IID_PPV_ARGS(&pipelineState));
    assert(SUCCEEDED(hr));
    return pipelineState;
}

void PipelineManager::CreateAllPipelines()
{
    // 各種パイプラインの作成
    CreateStandardPipelines();
    CreateParticlePipelines();
    CreateSpritePipelines();
    CreateBubblePipelines();
    CreateRenderPipelines();
    CreateSkinningPipelines();
    CreateLine3dPipelines();
    CreateSkyboxPipelines();
    CreateGPUParticlePipelines();
    CreateShadowMapPipelines();
    CreateDeferredPipelines();
}

} // namespace Hagine
