#include "PostEffectRenderer.h"
#include <graphics/pipeline/ComputeEffectPipeline.h>
#include <graphics/texture/TextureManager.h>
#include <render/ToneMapSettings.h>
#include <render/deferred/DeferredRenderer.h>
#include <render/raytracing/RaytracingScene.h>
#include <shadow/ShadowMap.h>
#include <skybox/SkyBox.h>
#include <algorithm>

namespace Hagine {
void PostEffectRenderer::Initialize(DirectXCommon *pDxCommon,
                                    SrvManager *pSrvManager,
                                    PipelineManager *psoManager)
{
    pDxCommon_ = pDxCommon;
    pSrvManager_ = pSrvManager;
    pPsoManager_ = psoManager;

    renderBuffer_.Initialize(pDxCommon_, pSrvManager_);
    dsvHandle_ = pDxCommon_->GetDSVCPUDescriptorHandle(0);
    finalResultRtvHandle_ = renderBuffer_.GetFinalResultRtvHandle();
    InitializeComputeSrvTable();
}

void PostEffectRenderer::InitializeForTarget(DirectXCommon *pDxCommon, SrvManager *pSrvManager, PipelineManager *psoManager,
                                             const PostEffectSource &source)
{
    pDxCommon_ = pDxCommon;
    pSrvManager_ = pSrvManager;
    pPsoManager_ = psoManager;
    customTarget_ = true;
    source_ = source;

    renderBuffer_.InitializeForTarget(pDxCommon_, pSrvManager_, source.width, source.height);
    finalResultRtvHandle_ = renderBuffer_.GetFinalResultRtvHandle();
    InitializeComputeSrvTable();
}

void PostEffectRenderer::Release()
{
    renderBuffer_.Release();
}

PostEffectSource PostEffectRenderer::Source() const
{
    if (customTarget_)
    {
        return source_;
    }
    PostEffectSource source;
    source.color = pDxCommon_->GetOffScreenResource();
    source.colorSrv = pDxCommon_->GetOffScreenGPUHandle();
    source.depth = pDxCommon_->GetDepthStencilResource();
    source.width = WinApp::GetVirtualWidth();
    source.height = WinApp::GetVirtualHeight();
    return source;
}

void PostEffectRenderer::BeginTarget()
{
    const PostEffectSource source = Source();
    PostEffectTarget::width = source.width;
    PostEffectTarget::height = source.height;
    if (!customTarget_)
    {
        return;
    }
    auto *pCommandList = pDxCommon_->GetCommandList().Get();
    const D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(source.width), static_cast<float>(source.height), 0.0f, 1.0f};
    const D3D12_RECT scissor{0, 0, static_cast<LONG>(source.width), static_cast<LONG>(source.height)};
    pCommandList->RSSetViewports(1, &viewport);
    pCommandList->RSSetScissorRects(1, &scissor);
}

void PostEffectRenderer::EndTarget()
{
    if (!customTarget_)
    {
        return;
    }
    auto *pCommandList = pDxCommon_->GetCommandList().Get();
    pCommandList->RSSetViewports(1, &pDxCommon_->GetRenderViewport());
    pCommandList->RSSetScissorRects(1, &pDxCommon_->GetRenderScissorRect());
}

void PostEffectRenderer::InitializeComputeSrvTable()
{
    // デスクリプタテーブルはヒープ上で連続している必要があるので、
    // テーブル×リング数ぶんの連続領域をまとめて押さえる。
    //
    // SrvManager は「Allocate() が返した番号 r に対して、実際に書き込むのは r+1」という
    // 規約で運用されている（素の r に書くと直前の確保分を上書きしてしまう）。
    // ここでもその規約に合わせ、確保した先頭 +1 をテーブルの先頭として使う。
    if (computeSrvTableReady_)
    {
        return;
    }
    const uint32_t totalDescriptors = kComputeSrvTableSize * kComputeSrvTableCount;

    uint32_t firstAllocated = 0;
    for (uint32_t i = 0; i < totalDescriptors; ++i)
    {
        const uint32_t index = pSrvManager_->Allocate();
        if (i == 0)
        {
            firstAllocated = index;
        }
        else if (index != firstAllocated + i)
        {
            // 連続で取れなかった場合はCS版を諦める（PS版で動き続ける）
            assert(false && "CS用SRVテーブルの連続領域を確保できませんでした");
            return;
        }
    }

    computeSrvTableBaseIndex_ = firstAllocated + 1;
    computeSrvTableCursor_ = 0;
    computeSrvTableReady_ = true;
}

D3D12_GPU_DESCRIPTOR_HANDLE PostEffectRenderer::BuildComputeSrvTable(const std::vector<ComputeInput> &inputs,
                                                                     bool isFirstInput,
                                                                     int inputPingPong,
                                                                     bool readFromScratch)
{
    // ここでデスクリプタを「コピー」してはいけない。
    // SrvManager のヒープはシェーダー可視（SHADER_VISIBLE）で、その手のヒープは
    // CPUからは書き込み専用なので CopyDescriptorsSimple のコピー元にできない
    // （D3D12 ERROR #654 COPY_DESCRIPTORS_WRITE_ONLY_DESCRIPTOR になる）。
    // 一方、シェーダー可視ヒープへ直接デスクリプタを「作る」のは許されているので、
    // テーブルの各スロットへその場で SRV を作り直す。
    //
    // 書き込む先はリングから1つ取る。使い回すと、同じフレーム内で後続のエフェクトが
    // 書き換えたデスクリプタを、先に積んだディスパッチまで読んでしまう。
    const uint32_t tableStart =
        computeSrvTableBaseIndex_ + computeSrvTableCursor_ * kComputeSrvTableSize;
    computeSrvTableCursor_ = (computeSrvTableCursor_ + 1) % kComputeSrvTableCount;

    const PostEffectSource source = Source();
    ID3D12Resource *pSceneDepth = source.depth ? source.depth : pDxCommon_->GetDepthStencilResource();

    for (size_t i = 0; i < inputs.size() && i < kComputeSrvTableSize; ++i)
    {
        const uint32_t slotIndex = tableStart + static_cast<uint32_t>(i);

        switch (inputs[i])
        {
        case ComputeInput::SourceColor:
        {
            // 2パス目以降は前パスが書いたスクラッチ、
            // 1パス目はチェーンの先頭ならシーンのオフスクリーン、以降は前段のピンポン
            ID3D12Resource *sourceResource = nullptr;
            if (readFromScratch)
            {
                sourceResource = renderBuffer_.GetComputeScratchResource().Get();
            }
            else if (isFirstInput)
            {
                sourceResource = source.color;
            }
            else
            {
                sourceResource = renderBuffer_.GetPingPongResource(inputPingPong).Get();
            }
            // フォーマットはリソース自身のものを使う（オフスクリーンはsRGB、チェーン内はFP16）
            pSrvManager_->CreateSRVforRenderTexture(slotIndex, sourceResource, DXGI_FORMAT_UNKNOWN);
            break;
        }
        case ComputeInput::EffectInput:
        {
            // パスが進んでも中間結果に差し替えず、常にエフェクトへの入力を指す
            ID3D12Resource *originalResource =
                isFirstInput ? source.color
                             : renderBuffer_.GetPingPongResource(inputPingPong).Get();
            pSrvManager_->CreateSRVforRenderTexture(slotIndex, originalResource, DXGI_FORMAT_UNKNOWN);
            break;
        }
        case ComputeInput::SceneDepth:
            pSrvManager_->CreateSRVforDepth(slotIndex, pSceneDepth);
            break;
        case ComputeInput::ShadowMap:
            // シャドウパスの終わりに GENERIC_READ へ移してあるので、CSからそのまま読める
            pSrvManager_->CreateSRVforShadowDepth(slotIndex, ShadowMap::GetInstance()->GetDepthResource());
            break;
        case ComputeInput::GBufferNormal:
        {
            // ディファードが無効だと G-Buffer の中身が無い。
            // SRV を作らないとテーブルに穴が空くので、代わりに深度を差しておき、
            // 実際に使うかどうかは定数バッファのフラグで判断させる
            DeferredRenderer *deferred = DeferredRenderer::GetInstance();
            if (deferred->IsEnabled())
            {
                pSrvManager_->CreateSRVforRenderTexture(slotIndex, deferred->GetNormalGBufferResource(),
                                                        DXGI_FORMAT_UNKNOWN);
            }
            else
            {
                pSrvManager_->CreateSRVforDepth(slotIndex, pSceneDepth);
            }
            break;
        }
        case ComputeInput::Tlas:
            // ここへ来る時点で TLAS は組めている（DispatchComputeEffect が先に確かめている）。
            // ポストエフェクトはシーン描画の後なので、スキンのBLASももう出来ている
            pSrvManager_->CreateSRVforTlas(slotIndex, RaytracingScene::GetInstance()->GetTlasGpuAddress());
            break;
        case ComputeInput::History:
        {
            // エフェクト自身が持つ前のフレームの結果。持っていなければ入力画像で穴を埋める
            ID3D12Resource *pHistory = pCurrentParams_ ? pCurrentParams_->GetHistoryResource() : nullptr;
            if (!pHistory)
            {
                pHistory = isFirstInput ? source.color
                                        : renderBuffer_.GetPingPongResource(inputPingPong).Get();
            }
            pSrvManager_->CreateSRVforRenderTexture(slotIndex, pHistory, DXGI_FORMAT_UNKNOWN);
            break;
        }
        case ComputeInput::EnvironmentCube:
        {
            TextureManager *pTextureManager = TextureManager::GetInstance();
            const std::string &cubePath = SkyBox::GetInstance()->GetTextureFilePath();
            ID3D12Resource *pCubeResource =
                cubePath.empty() ? nullptr : pTextureManager->GetTextureResource(cubePath);
            if (pCubeResource)
            {
                const DirectX::TexMetadata &metaData = pTextureManager->GetMetaData(cubePath);
                pSrvManager_->CreateSRVforTextureCube(slotIndex, pCubeResource, metaData.format,
                                                      static_cast<UINT>(metaData.mipLevels));
            }
            else
            {
                // スカイボックス未設定。穴を空けないよう深度で埋める（使う側がフラグで判断）
                pSrvManager_->CreateSRVforDepth(slotIndex, pSceneDepth);
            }
            break;
        }
        }
    }

    return pSrvManager_->GetGPUDescriptorHandle(tableStart);
}

void PostEffectRenderer::Draw(PostEffectChain &effectChain, float deltaTime)
{
    effectChain.ReleaseRetired();
    BeginTarget();
    const std::vector<int> enabledIndices = effectChain.GetEnabledSlotIndices();

    if (enabledIndices.empty())
    {
        DrawToFinalResult();
        CopyFinalResultToBackBuffer();
        return;
    }

    // 時間パラメータの更新（時間依存エフェクト向け）
    for (int idx : enabledIndices)
    {
        IPostEffectParams *params = effectChain.GetParams(idx);
        if (params)
        {
            params->UpdateTime(deltaTime);
        }
    }

    ApplyEffectChain(effectChain, enabledIndices);
    CopyFinalResultToBackBuffer();
}

void PostEffectRenderer::ApplyEffectChain(PostEffectChain &effectChain, const std::vector<int> &enabledIndices)
{
    // ピンポンバッファで順番にエフェクトを適用する。
    // エフェクトの書き込み先は必ずピンポン（リニアFP16）で、最終結果テクスチャ（sRGB）へは
    // 最後にコピーパスで書き戻す。こうしておくと、
    //   ・エフェクトのPSOはフォーマット1種類（FP16）で済む
    //   ・チェーンの途中で8bitに丸められない
    //   ・最終結果はsRGBのままなのでUI合成やImGui表示に影響しない
    bool isFirstInput = true;
    int currentPingPong = 0;
    int outputPingPong = 0;

    for (size_t i = 0; i < enabledIndices.size(); ++i)
    {
        const int slotIdx = enabledIndices[i];
        const EffectSlot &slot = effectChain.GetSlots()[slotIdx];

        // CS版を持つエフェクトはそちらで処理し、持たない／生成に失敗した場合はPS版で描く
        if (!DispatchComputeEffect(slot, isFirstInput, currentPingPong, outputPingPong))
        {
            DrawSingleEffect(slot, isFirstInput, currentPingPong, outputPingPong);
        }

        currentPingPong = outputPingPong;
        outputPingPong = 1 - outputPingPong;
        isFirstInput = false;
    }

    // チェーンの出口: 最後に書いたピンポン(FP16リニア) → 最終結果(sRGB)
    ResolveChainToFinalResult(currentPingPong);
}

bool PostEffectRenderer::DispatchComputeEffect(const EffectSlot &slot,
                                               bool isFirstInput,
                                               int inputPingPong,
                                               int outputPingPong)
{
    if (!slot.params || !computeSrvTableReady_)
    {
        return false;
    }
    const std::string csFile = slot.params->GetComputeShaderFile();
    if (csFile.empty())
    {
        return false; // このエフェクトはCS版を持たない
    }

    // 加速構造を要求するエフェクトは、それが組めないフレームでは走らせない。
    // 加速構造のSRVは他の物で代用できない（テーブルに穴が空くか、型の違う物を差すことになる）ので、
    // 素通しのフォールバックへ落とすのが唯一安全な扱い
    {
        const std::vector<ComputeInput> inputs = slot.params->GetComputeInputs();
        const bool needsTlas = std::find(inputs.begin(), inputs.end(), ComputeInput::Tlas) != inputs.end();
        if (needsTlas)
        {
            RaytracingScene *pScene = RaytracingScene::GetInstance();
            if (!pScene->IsAvailable())
            {
                return false;
            }
            // 要求を出しておく。組めるようになるのは次のフレームから
            pScene->RequestUse();
            pScene->EnsureTlas();
            if (!pScene->HasValidTlas())
            {
                return false;
            }
        }
    }

    // 入力に深度が含まれるなら、深度は補間してはいけないのでポイントサンプラーを割り当てる。
    // s0 = 画像用の線形クランプ、s1 = 深度用のポイントクランプ、という並びで統一している。
    const std::vector<ShaderRootSignature::SamplerPreset> samplers = {
        ShaderRootSignature::SamplerPreset::LinearClamp,
        ShaderRootSignature::SamplerPreset::PointClamp,
    };

    // RayQuery を使うエフェクトだけ cs_6_5 を要求する（既定は cs_6_0）
    const ComputeEffectProgram *program =
        ComputeEffectPipeline::GetInstance()->Get(csFile, samplers, slot.params->GetComputeShaderProfile());
    if (!program)
    {
        return false; // コンパイル失敗などのときはPS版へフォールバック
    }

    auto *pCommandList = pDxCommon_->GetCommandList().Get();
    const PostEffectSource source = Source();
    const uint32_t width = source.width;
    const uint32_t height = source.height;
    const std::vector<ComputeInput> inputs = slot.params->GetComputeInputs();
    const int passCount = (std::max)(1, slot.params->GetComputePassCount());

    // 中間パスはスクラッチへ、最終パスだけ呼び出し側が期待する outputPingPong へ書く。
    // （ピンポン2枚は入力用と出力用で埋まっているので、往復させると入出力が同じになってしまう）
    //
    // isFirstInput / inputPingPong は「このエフェクトへの入力がどこか」を表すので、
    // パスが進んでも書き換えない。パスが進んだかどうかは readFromScratch だけで表す
    // （ComputeInput::EffectInput が元画像を指し続けられるようにするため）。
    bool readFromScratch = false;

    const UINT groupX = (width + program->threadGroupSizeX - 1) / program->threadGroupSizeX;
    const UINT groupY = (height + program->threadGroupSizeY - 1) / program->threadGroupSizeY;

    // History を差すときに「どのエフェクトの」履歴かを BuildComputeSrvTable へ伝える
    pCurrentParams_ = slot.params.get();

    for (int pass = 0; pass < passCount; ++pass)
    {
        const bool isLastPass = (pass == passCount - 1);
        ID3D12Resource *dstResource = isLastPass
                                          ? renderBuffer_.GetPingPongResource(outputPingPong).Get()
                                          : renderBuffer_.GetComputeScratchResource().Get();

        pDxCommon_->BarrierTransition(dstResource,
                                      D3D12_RESOURCE_STATE_GENERIC_READ,
                                      D3D12_RESOURCE_STATE_UNORDERED_ACCESS);

        pCommandList->SetPipelineState(program->pipelineState.Get());
        pCommandList->SetComputeRootSignature(program->rootSignature.Get());

        // 入力（t0..）
        if (program->rootSignature.GetSrvTableIndex() != UINT_MAX)
        {
            pCommandList->SetComputeRootDescriptorTable(
                program->rootSignature.GetSrvTableIndex(),
                BuildComputeSrvTable(inputs, isFirstInput, inputPingPong, readFromScratch));
        }
        // 出力（u0）
        if (program->rootSignature.GetUavTableIndex() != UINT_MAX)
        {
            pCommandList->SetComputeRootDescriptorTable(
                program->rootSignature.GetUavTableIndex(),
                isLastPass ? renderBuffer_.GetPingPongUavHandleGPU(outputPingPong)
                           : renderBuffer_.GetComputeScratchUavHandleGPU());
        }

        // エフェクト固有の定数バッファ（b0）
        slot.params->ApplyCompute(pCommandList,
                                  program->rootSignature.GetRootParameterIndex(D3D12_DESCRIPTOR_RANGE_TYPE_CBV, 0),
                                  pass, width, height);

        // スレッドグループ数はシェーダーの numthreads から求める（C++側に定数を持たない）
        pCommandList->Dispatch(groupX, groupY, 1);

        pDxCommon_->BarrierTransition(dstResource,
                                      D3D12_RESOURCE_STATE_UNORDERED_ACCESS,
                                      D3D12_RESOURCE_STATE_GENERIC_READ);

        // 次のパスは今書いたスクラッチを入力にする
        readFromScratch = true;
    }
    pCurrentParams_ = nullptr;

    // 結果を次のフレームへ持ち越すエフェクト（残像など）に出力を渡す
    slot.params->OnComputeFinished(pCommandList, renderBuffer_.GetPingPongResource(outputPingPong).Get(), pDxCommon_);

    return true;
}

void PostEffectRenderer::ResolveChainToFinalResult(int srcPingPong)
{
    auto *pCommandList = pDxCommon_->GetCommandList().Get();

    pDxCommon_->BarrierTransition(renderBuffer_.GetFinalResultResource().Get(),
                                  D3D12_RESOURCE_STATE_GENERIC_READ,
                                  D3D12_RESOURCE_STATE_RENDER_TARGET);
    pCommandList->OMSetRenderTargets(1, &finalResultRtvHandle_, false, nullptr);

    // チェーンを抜けた HDR を、ここで一度だけトーンマップして「見える範囲」へ収める。
    // この後に重なる UI は影響を受けない
    DrawToneMapped(renderBuffer_.GetPingPongSrvHandleGPU(srcPingPong));

    pDxCommon_->BarrierTransition(renderBuffer_.GetFinalResultResource().Get(),
                                  D3D12_RESOURCE_STATE_RENDER_TARGET,
                                  D3D12_RESOURCE_STATE_GENERIC_READ);
}

void PostEffectRenderer::DrawToneMapped(D3D12_GPU_DESCRIPTOR_HANDLE srcSrv)
{
    auto *pCommandList = pDxCommon_->GetCommandList().Get();

    // 中間ステージでは前ステージの結果が既にトーンマップ済みなので、素通しのコピーにする。
    // 二重に掛けると背景だけ暗く沈んでしまう
    if (!applyToneMap_)
    {
        pPsoManager_->DrawCommonSetting(PipelineType::Render, BlendMode::Normal, ShaderMode::None);
        pCommandList->SetGraphicsRootDescriptorTable(
            pPsoManager_->GetCurrentRootSignature()->GetSrvIndex(0), srcSrv);
        pCommandList->DrawInstanced(3, 1, 0, 0);
        return;
    }

    ToneMapSettings::GetInstance()->Update();

    pPsoManager_->DrawCommonSetting(PipelineType::ToneMap, BlendMode::Normal, ShaderMode::None);
    const ShaderRootSignature *rootSignature = pPsoManager_->GetCurrentRootSignature();
    pCommandList->SetGraphicsRootDescriptorTable(rootSignature->GetSrvIndex(0), srcSrv);
    pCommandList->SetGraphicsRootConstantBufferView(rootSignature->GetCbvIndex(0),
                                                    ToneMapSettings::GetInstance()->GetGpuAddress());
    pCommandList->DrawInstanced(3, 1, 0, 0);
}

void PostEffectRenderer::DrawWithoutCopy(PostEffectChain &effectChain, float deltaTime)
{
    effectChain.ReleaseRetired();
    BeginTarget();
    const std::vector<int> enabledIndices = effectChain.GetEnabledSlotIndices();
    if (enabledIndices.empty())
    {
        DrawToFinalResult();
        EndTarget();
        return;
    }
    for (int idx : enabledIndices)
    {
        if (IPostEffectParams *p = effectChain.GetParams(idx))
        {
            p->UpdateTime(deltaTime);
        }
    }
    ApplyEffectChain(effectChain, enabledIndices);
    EndTarget();
    // CopyFinalResultToBackBuffer は呼ばない
}

void PostEffectRenderer::BeginCompositePass()
{
    auto *pCommandList = pDxCommon_->GetCommandList().Get();
    pDxCommon_->BarrierTransition(renderBuffer_.GetFinalResultResource().Get(),
                                 D3D12_RESOURCE_STATE_GENERIC_READ,
                                 D3D12_RESOURCE_STATE_RENDER_TARGET);
    pCommandList->OMSetRenderTargets(1, &finalResultRtvHandle_, false, &dsvHandle_);
}

void PostEffectRenderer::EndCompositePass()
{
    pDxCommon_->BarrierTransition(renderBuffer_.GetFinalResultResource().Get(),
                                 D3D12_RESOURCE_STATE_RENDER_TARGET,
                                 D3D12_RESOURCE_STATE_GENERIC_READ);
}

void PostEffectRenderer::BlitToOffScreen(D3D12_GPU_DESCRIPTOR_HANDLE srcSrv)
{
    auto *pCommandList = pDxCommon_->GetCommandList().Get();
    // PreRenderTexture() によりオフスクリーンは既に RENDER_TARGET 状態
    D3D12_CPU_DESCRIPTOR_HANDLE offScreenRtv = pDxCommon_->GetRTVCPUDescriptorHandle(2);
    pCommandList->OMSetRenderTargets(1, &offScreenRtv, false, &dsvHandle_);
    // 前ステージの結果は既にトーンマップ済み（0〜1）なので、ここでは素通しでよい。
    // オフスクリーンもチェーン内も同じリニアFP16なので、チェーン内用のコピーをそのまま使う
    pPsoManager_->DrawCommonSetting(PipelineType::Render, BlendMode::Normal, ShaderMode::None);
    pCommandList->SetGraphicsRootDescriptorTable(pPsoManager_->GetCurrentRootSignature()->GetSrvIndex(0), srcSrv);
    pCommandList->DrawInstanced(3, 1, 0, 0);
    // オフスクリーンは RENDER_TARGET のまま（以降の3D描画のため）
}

void PostEffectRenderer::DrawToFinalResult()
{
    auto *pCommandList = pDxCommon_->GetCommandList().Get();

    pDxCommon_->BarrierTransition(renderBuffer_.GetFinalResultResource().Get(),
                                 D3D12_RESOURCE_STATE_GENERIC_READ,
                                 D3D12_RESOURCE_STATE_RENDER_TARGET);

    pCommandList->OMSetRenderTargets(1, &finalResultRtvHandle_, false, customTarget_ ? nullptr : &dsvHandle_);

    D3D12_CLEAR_VALUE cv = pDxCommon_->GetClearColorValue();
    const float clearColor[4] = {cv.Color[0], cv.Color[1], cv.Color[2], cv.Color[3]};
    pCommandList->ClearRenderTargetView(finalResultRtvHandle_, clearColor, 0, nullptr);

    // エフェクトが1つも無いときも、HDR のままでは画面に出せないのでトーンマップは通す
    DrawToneMapped(Source().colorSrv);

    pDxCommon_->BarrierTransition(renderBuffer_.GetFinalResultResource().Get(),
                                 D3D12_RESOURCE_STATE_RENDER_TARGET,
                                 D3D12_RESOURCE_STATE_GENERIC_READ);
}

void PostEffectRenderer::CopyFinalResultToBackBuffer()
{
    auto *pCommandList = pDxCommon_->GetCommandList().Get();

    UINT backBufferIndex = pDxCommon_->GetSwapChain()->GetCurrentBackBufferIndex();
    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = pDxCommon_->GetRTVCPUDescriptorHandle(backBufferIndex);

    // バックバッファは実ウィンドウサイズなので、仮想解像度の深度バッファは束縛しない
    // （このパスは深度不使用。サイズ不一致の検証エラーも防ぐ）
    pCommandList->OMSetRenderTargets(1, &rtvHandle, false, nullptr);

    // レターボックス込みの最終合成用ビューポートで仮想解像度→実ウィンドウサイズへ拡縮する
    pCommandList->RSSetViewports(1, &pDxCommon_->GetPresentViewport());
    pCommandList->RSSetScissorRects(1, &pDxCommon_->GetPresentScissorRect());

    // チェーン内はリニアFP16、バックバッファは sRGB とフォーマットが違うため、
    // ここだけ専用のパイプライン（PresentCopy）を使う。sRGBへのエンコードはRTVが行う。
    pPsoManager_->DrawCommonSetting(PipelineType::PresentCopy, BlendMode::Normal, ShaderMode::None);
    pCommandList->SetGraphicsRootDescriptorTable(pPsoManager_->GetCurrentRootSignature()->GetSrvIndex(0), renderBuffer_.GetFinalResultSrvHandleGPU());
    pCommandList->DrawInstanced(3, 1, 0, 0);

    // 後続の描画（次フレームのオフスクリーンパス等）のためにレンダリング用ビューポートへ戻す
    pCommandList->RSSetViewports(1, &pDxCommon_->GetRenderViewport());
    pCommandList->RSSetScissorRects(1, &pDxCommon_->GetRenderScissorRect());
}

void PostEffectRenderer::DrawSingleEffect(const EffectSlot &slot,
                                          bool isFirstInput,
                                          int inputPingPong,
                                          int outputRtvIndex)
{
    assert(slot.occupied && slot.params);
    auto *pCommandList = pDxCommon_->GetCommandList().Get();

    D3D12_CLEAR_VALUE cv = pDxCommon_->GetClearColorValue();
    const float clearColor[4] = {cv.Color[0], cv.Color[1], cv.Color[2], cv.Color[3]};

    // --- 出力先の設定 ---
    // エフェクトの書き込み先は必ずピンポンバッファ（リニアFP16）。
    // 最終結果テクスチャ(sRGB)へはチェーンの最後に ResolveChainToFinalResult でまとめて書き戻す。
    assert(outputRtvIndex >= 0 && outputRtvIndex < renderBuffer_.GetPingPongBufferCount());
    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = renderBuffer_.GetPingPongRtvHandle(outputRtvIndex);
    pDxCommon_->BarrierTransition(renderBuffer_.GetPingPongResource(outputRtvIndex).Get(),
                                  D3D12_RESOURCE_STATE_GENERIC_READ,
                                  D3D12_RESOURCE_STATE_RENDER_TARGET);
    pCommandList->OMSetRenderTargets(1, &rtvHandle, false, customTarget_ ? nullptr : &dsvHandle_);
    pCommandList->ClearRenderTargetView(rtvHandle, clearColor, 0, nullptr);

    // --- パイプライン & シェーダーパラメータ設定 ---
    ShaderMode mode = slot.params->GetMode();
    pPsoManager_->DrawCommonSetting(PipelineType::Render, BlendMode::Normal, mode);
    slot.params->Apply(pCommandList, pSrvManager_, pDxCommon_);

    // --- 入力テクスチャの設定 ---
    const D3D12_GPU_DESCRIPTOR_HANDLE sourceSrv = Source().colorSrv;
    if (isFirstInput)
    {
        pCommandList->SetGraphicsRootDescriptorTable(pPsoManager_->GetCurrentRootSignature()->GetSrvIndex(0), sourceSrv);
    }
    else
    {
        if (inputPingPong >= 0 && inputPingPong < renderBuffer_.GetPingPongBufferCount())
        {
            pCommandList->SetGraphicsRootDescriptorTable(pPsoManager_->GetCurrentRootSignature()->GetSrvIndex(0), renderBuffer_.GetPingPongSrvHandleGPU(inputPingPong));
        }
        else
        {
            // フォールバック
            pCommandList->SetGraphicsRootDescriptorTable(pPsoManager_->GetCurrentRootSignature()->GetSrvIndex(0), sourceSrv);
        }
    }

    // --- 描画 ---
    pCommandList->DrawInstanced(3, 1, 0, 0);

    // --- バリア遷移（読み取り可能状態へ戻す）---
    pDxCommon_->BarrierTransition(renderBuffer_.GetPingPongResource(outputRtvIndex).Get(),
                                  D3D12_RESOURCE_STATE_RENDER_TARGET,
                                  D3D12_RESOURCE_STATE_GENERIC_READ);
}
} // namespace Hagine
