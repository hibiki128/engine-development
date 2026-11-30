#include "RendererBuffer.h"

namespace Hagine {
void RenderBuffer::Initialize(DirectXCommon *pDxCommon, SrvManager *pSrvManager)
{
    assert(pDxCommon);
    assert(pSrvManager);
    pDxCommon_ = pDxCommon;
    pSrvManager_ = pSrvManager;
    width_ = WinApp::GetVirtualWidth();
    height_ = WinApp::GetVirtualHeight();
    CreatePingPongBuffers();
    CreateFinalResultTexture();
    CreateComputeScratchTexture();
}

void RenderBuffer::InitializeForTarget(DirectXCommon *pDxCommon, SrvManager *pSrvManager, uint32_t width, uint32_t height)
{
    assert(pDxCommon);
    assert(pSrvManager);
    pDxCommon_ = pDxCommon;
    pSrvManager_ = pSrvManager;
    width_ = (std::max)(width, 1u);
    height_ = (std::max)(height, 1u);

    // ピンポン2枚と最終結果の3つ分
    rtvHeap_ = pDxCommon_->CreateDescriptorHeap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kPingPongBufferCount + 1, false);

    CreatePingPongBuffers();
    CreateFinalResultTexture();
    CreateComputeScratchTexture();
}

void RenderBuffer::Release()
{
    for (uint32_t index : allocatedSrvs_)
    {
        pSrvManager_->FreeDeferred(index);
    }
    allocatedSrvs_.clear();
}

D3D12_CPU_DESCRIPTOR_HANDLE RenderBuffer::RtvHandle(int slot) const
{
    const UINT descriptorSize = pDxCommon_->GetDevice()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    if (rtvHeap_)
    {
        D3D12_CPU_DESCRIPTOR_HANDLE handle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
        handle.ptr += static_cast<SIZE_T>(slot) * descriptorSize;
        return handle;
    }
    // メイン画面用: バックバッファ(0,1) + オフスクリーン(2) の次から
    D3D12_CPU_DESCRIPTOR_HANDLE handle = pDxCommon_->GetRTVDescriptorHeap()->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(3 + slot) * descriptorSize;
    return handle;
}

uint32_t RenderBuffer::AllocateSrv()
{
    const uint32_t reserved = pSrvManager_->Allocate();
    if (rtvHeap_)
    {
        allocatedSrvs_.push_back(reserved);
    }
    return reserved + 1;
}

void RenderBuffer::CreateComputeScratchTexture()
{
    // 分離フィルタのようにパスを重ねるCSでは、入力バッファへそのまま書き戻せない。
    // ピンポン2枚は入力用と出力用で埋まっているので、中間置き場を1枚別に用意する。
    D3D12_CLEAR_VALUE clearValue = pDxCommon_->GetClearColorValue();
    clearValue.Format = kPingPongFormat;

    computeScratchResource_ = pDxCommon_->CreateRenderTextureResource(
        width_, height_, kPingPongFormat, clearValue, /*allowUAV=*/true);

    const uint32_t srvIndex = AllocateSrv();
    pSrvManager_->CreateSRVforRenderTexture(srvIndex, computeScratchResource_.Get(), kPingPongFormat);
    computeScratchSrvHandleCPU_ = pSrvManager_->GetCPUDescriptorHandle(srvIndex);

    const uint32_t uavIndex = AllocateSrv();
    pSrvManager_->CreateUAVforTexture2D(uavIndex, computeScratchResource_.Get(), kPingPongFormat);
    computeScratchUavHandleGPU_ = pSrvManager_->GetGPUDescriptorHandle(uavIndex);
}

void RenderBuffer::CreatePingPongBuffers()
{
    // ピンポンバッファはリニア空間の FP16 で持つ。
    //  ・sRGB フォーマットには UAV を作れないため、コンピュートシェーダーで書くには非sRGBが必須
    //  ・8bit だとエフェクトを重ねるたびに階調が落ちる（ブラー・ブルーム・DoFで顕著）
    //  ・1.0 を超える明るさをそのまま扱える（ブルームがここで効く）
    // シーンのオフスクリーンも同じリニアFP16なので、途中で色空間の変換は起きない。
    // 0〜1 に収めるのはチェーン出口のトーンマップだけが行う。
    D3D12_CLEAR_VALUE clearValue = pDxCommon_->GetClearColorValue();
    clearValue.Format = kPingPongFormat;

    for (int i = 0; i < kPingPongBufferCount; ++i)
    {
        // レンダーターゲット兼UAVとして作る（PS版エフェクトとCS版エフェクトの両方が書けるように）
        pingPongResources_[i] = pDxCommon_->CreateRenderTextureResource(
            width_, height_, kPingPongFormat, clearValue, /*allowUAV=*/true);

        // SRV作成
        pingPongSrvIndices_[i] = AllocateSrv();
        pSrvManager_->CreateSRVforRenderTexture(pingPongSrvIndices_[i], pingPongResources_[i].Get(), kPingPongFormat);
        pingPongSrvHandlesCPU_[i] = pSrvManager_->GetCPUDescriptorHandle(pingPongSrvIndices_[i]);
        pingPongSrvHandlesGPU_[i] = pSrvManager_->GetGPUDescriptorHandle(pingPongSrvIndices_[i]);

        // UAV作成（コンピュートシェーダーの書き込み先）
        pingPongUavIndices_[i] = AllocateSrv();
        pSrvManager_->CreateUAVforTexture2D(pingPongUavIndices_[i], pingPongResources_[i].Get(), kPingPongFormat);
        pingPongUavHandlesGPU_[i] = pSrvManager_->GetGPUDescriptorHandle(pingPongUavIndices_[i]);

        // RTV作成
        pingPongRtvHandles_[i] = RtvHandle(i);
        D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
        rtvDesc.Format = kPingPongFormat;
        rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        pDxCommon_->GetDevice()->CreateRenderTargetView(pingPongResources_[i].Get(), &rtvDesc, pingPongRtvHandles_[i]);
    }
}

void RenderBuffer::CreateFinalResultTexture()
{
    // 最終結果テクスチャもシーンと同じリニアFP16にする。
    // ここには UI（スプライト・パーティクル・シーン遷移）も直接描き込まれるが、
    // オフスクリーンとこのテクスチャの両方を同じフォーマットにそろえてあるので、
    // それらのパイプラインは1種類のままでよい（片方だけ変えると別PSOが要る）。
    //
    // チェーン出口のトーンマップを通した後の「見える範囲（0〜1）の値」がここに入るので、
    // UI はその上へ素直に重ねればよく、UIの色がトーンマップで変わることもない。
    finalResultResource_ = pDxCommon_->CreateRenderTextureResource(
        width_, height_,
        pDxCommon_->GetClearColorValue().Format,
        pDxCommon_->GetClearColorValue());

    // SRV作成（ImGui表示用）
    finalResultSrvIndex_ = AllocateSrv();
    pSrvManager_->CreateSRVforRenderTexture(finalResultSrvIndex_, finalResultResource_.Get());
    finalResultSrvHandleCPU_ = pSrvManager_->GetCPUDescriptorHandle(finalResultSrvIndex_);
    finalResultSrvHandleGPU_ = pSrvManager_->GetGPUDescriptorHandle(finalResultSrvIndex_);

    // RTV作成（ピンポンバッファの次の位置）
    finalResultRtvHandle_ = RtvHandle(kPingPongBufferCount);
    D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
    rtvDesc.Format = kSceneColorFormat;
    rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    pDxCommon_->GetDevice()->CreateRenderTargetView(finalResultResource_.Get(), &rtvDesc, finalResultRtvHandle_);
}
} // namespace Hagine
