#include "RenderTexture.h"
#include "RenderTextureManager.h"
#include <DirectXCommon.h>
#include <MyMath.h>
#include <algorithm>
#include <camera/Camera.h>
#include <camera/CameraManager.h>
#include <graphics/srv/SrvManager.h>
#include <graphics/texture/TextureManager.h>
#include <light/LightGroup.h>
#include <object/base/BaseObjectManager.h>
#include <particle/ParticleEmitter.h>
#include <particle/gpu/ParticleCSSpawner.h>
#include <render/RenderView.h>
#include <skybox/SkyBox.h>

namespace Hagine {

RenderTexture::RenderTexture(const std::string &name, uint32_t width, uint32_t height)
    : name_(name)
{
    settings_.width = std::clamp(width, kMinSize, kMaxSize);
    settings_.height = std::clamp(height, kMinSize, kMaxSize);
    CreateTargets();
}

RenderTexture::~RenderTexture()
{
    RenderTextureManager *pManager = RenderTextureManager::GetInstance();
    ReleaseTargets();
    TextureManager::GetInstance()->UnbindRenderTexture(GetTexturePath());
    for (auto &sprite : sprites_)
    {
        pManager->Retire(std::move(sprite->sprite));
    }
}

std::string RenderTexture::GetTexturePath() const
{
    return std::string(TextureManager::kRenderTexturePrefix) + name_;
}

D3D12_GPU_DESCRIPTOR_HANDLE RenderTexture::GetResultHandle() const
{
    return SrvManager::GetInstance()->GetGPUDescriptorHandle(offScreen_ ? offScreen_->GetFinalResultSrvIndex() : 0);
}

void RenderTexture::Transition(ID3D12GraphicsCommandList *pCommandList, ID3D12Resource *pResource,
                               D3D12_RESOURCE_STATES &state, D3D12_RESOURCE_STATES next)
{
    if (state == next)
    {
        return;
    }
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource = pResource;
    barrier.Transition.StateBefore = state;
    barrier.Transition.StateAfter = next;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    pCommandList->ResourceBarrier(1, &barrier);
    state = next;
}

// -------------------------------------------------------
// 描画先
// -------------------------------------------------------

void RenderTexture::CreateTargets()
{
    DirectXCommon *pDxCommon = DirectXCommon::GetInstance();
    SrvManager *pSrvManager = SrvManager::GetInstance();
    ID3D12Device *pDevice = pDxCommon->GetDevice().Get();

    // シーンを描く先（オブジェクト・スプライトのパイプラインと同じ HDR の形式）
    D3D12_CLEAR_VALUE clearValue{};
    clearValue.Format = kSceneColorFormat;
    clearValue.Color[0] = settings_.clearColor.x;
    clearValue.Color[1] = settings_.clearColor.y;
    clearValue.Color[2] = settings_.clearColor.z;
    clearValue.Color[3] = settings_.clearColor.w;
    color_ = pDxCommon->CreateRenderTextureResource(settings_.width, settings_.height, kSceneColorFormat, clearValue);
    colorState_ = D3D12_RESOURCE_STATE_GENERIC_READ;

    rtvHeap_ = pDxCommon->CreateDescriptorHeap(D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1, false);
    rtv_ = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
    D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
    rtvDesc.Format = kSceneColorFormat;
    rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
    pDevice->CreateRenderTargetView(color_.Get(), &rtvDesc, rtv_);

    colorSrvIndex_ = pSrvManager->Allocate() + 1;
    pSrvManager->CreateSRVforRenderTexture(colorSrvIndex_, color_.Get());

    // 深度（パイプラインが要求する D24S8）
    depth_ = pDxCommon->CreateAdditionalDepthResource(static_cast<int32_t>(settings_.width), static_cast<int32_t>(settings_.height));
    depthState_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    dsvHeap_ = pDxCommon->CreateDescriptorHeap(D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1, false);
    dsv_ = dsvHeap_->GetCPUDescriptorHandleForHeapStart();
    D3D12_DEPTH_STENCIL_VIEW_DESC dsvDesc{};
    dsvDesc.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    dsvDesc.ViewDimension = D3D12_DSV_DIMENSION_TEXTURE2D;
    pDevice->CreateDepthStencilView(depth_.Get(), &dsvDesc, dsv_);

    // ポストエフェクト（入力はこの描画先）
    PostEffectSource source;
    source.color = color_.Get();
    source.colorSrv = pSrvManager->GetGPUDescriptorHandle(colorSrvIndex_);
    source.depth = depth_.Get();
    source.width = settings_.width;
    source.height = settings_.height;
    offScreen_ = std::make_unique<OffScreen>();
    offScreen_->InitializeForTarget(source);

    // テクスチャ名の差し先を描いた結果へ向ける
    TextureManager::GetInstance()->BindRenderTexture(GetTexturePath(), offScreen_->GetFinalResultResource(),
                                                     settings_.width, settings_.height);
    for (auto &sprite : sprites_)
    {
        ApplySprite(*sprite);
    }

    created_ = true;
    hasRendered_ = false;
}

json RenderTexture::ReleaseTargets()
{
    if (!created_)
    {
        return json::object();
    }
    RenderTextureManager *pManager = RenderTextureManager::GetInstance();
    json effects = offScreen_->EffectsToJson();

    offScreen_->Release();
    SrvManager::GetInstance()->FreeDeferred(colorSrvIndex_ - 1);
    colorSrvIndex_ = 0;

    pManager->Retire(std::move(offScreen_));
    pManager->Retire(std::move(color_));
    pManager->Retire(std::move(depth_));
    pManager->Retire(std::move(rtvHeap_));
    pManager->Retire(std::move(dsvHeap_));

    created_ = false;
    return effects;
}

void RenderTexture::Resize(uint32_t width, uint32_t height)
{
    width = std::clamp(width, kMinSize, kMaxSize);
    height = std::clamp(height, kMinSize, kMaxSize);
    if (created_ && width == settings_.width && height == settings_.height)
    {
        return;
    }
    const json effects = ReleaseTargets();
    settings_.width = width;
    settings_.height = height;
    CreateTargets();
    offScreen_->EffectsFromJson(effects);
}

void RenderTexture::SetClearColor(const Vector4 &color)
{
    if (color.x == settings_.clearColor.x && color.y == settings_.clearColor.y &&
        color.z == settings_.clearColor.z && color.w == settings_.clearColor.w)
    {
        return;
    }
    const json effects = ReleaseTargets();
    settings_.clearColor = color;
    CreateTargets();
    offScreen_->EffectsFromJson(effects);
}

void RenderTexture::Rename(const std::string &name)
{
    TextureManager *pTextureManager = TextureManager::GetInstance();
    pTextureManager->UnbindRenderTexture(GetTexturePath());
    name_ = name;
    if (created_)
    {
        pTextureManager->BindRenderTexture(GetTexturePath(), offScreen_->GetFinalResultResource(),
                                           settings_.width, settings_.height);
    }
}

// -------------------------------------------------------
// コードからの描画
// -------------------------------------------------------

void RenderTexture::Register(const std::string &name, std::function<void(const ViewProjection &)> draw)
{
    for (auto &[entryName, entryDraw] : draws_)
    {
        if (entryName == name)
        {
            entryDraw = std::move(draw);
            return;
        }
    }
    draws_.emplace_back(name, std::move(draw));
}

void RenderTexture::Unregister(const std::string &name)
{
    std::erase_if(draws_, [&name](const auto &entry) { return entry.first == name; });
}

bool RenderTexture::NeedsView() const
{
    return !settings_.cameraName.empty() || !draws_.empty();
}

// -------------------------------------------------------
// スプライト
// -------------------------------------------------------

RenderTextureSprite *RenderTexture::AddSprite(const std::string &name, const std::string &texturePath)
{
    std::string unique = name.empty() ? std::string("Sprite") : name;
    for (int suffix = 1; FindSprite(unique); ++suffix)
    {
        unique = name + "_" + std::to_string(suffix);
    }

    auto entry = std::make_unique<RenderTextureSprite>();
    entry->name = unique;
    entry->texturePath = texturePath;
    entry->position = {settings_.width * 0.5f, settings_.height * 0.5f};
    entry->sprite = std::make_unique<Sprite>();
    entry->sprite->Initialize(texturePath, entry->position);
    entry->size = entry->sprite->GetSize();
    ApplySprite(*entry);
    sprites_.push_back(std::move(entry));
    return sprites_.back().get();
}

void RenderTexture::RemoveSprite(const std::string &name)
{
    auto it = std::find_if(sprites_.begin(), sprites_.end(), [&name](const auto &s) { return s->name == name; });
    if (it == sprites_.end())
    {
        return;
    }
    RenderTextureManager::GetInstance()->Retire(std::move((*it)->sprite));
    sprites_.erase(it);
}

RenderTextureSprite *RenderTexture::FindSprite(const std::string &name)
{
    for (auto &sprite : sprites_)
    {
        if (sprite->name == name)
        {
            return sprite.get();
        }
    }
    return nullptr;
}

void RenderTexture::MoveSprite(int from, int to)
{
    const int count = static_cast<int>(sprites_.size());
    if (from < 0 || from >= count || to < 0 || to >= count || from == to)
    {
        return;
    }
    auto moving = std::move(sprites_[from]);
    sprites_.erase(sprites_.begin() + from);
    sprites_.insert(sprites_.begin() + to, std::move(moving));
}

void RenderTexture::SetSpriteTexture(RenderTextureSprite &sprite, const std::string &texturePath)
{
    sprite.texturePath = texturePath;
    if (sprite.sprite)
    {
        sprite.sprite->SetTexturePath(texturePath);
    }
}

void RenderTexture::ApplySprite(RenderTextureSprite &sprite)
{
    if (!sprite.sprite)
    {
        return;
    }
    Sprite &body = *sprite.sprite;
    body.SetScreenSize({static_cast<float>(settings_.width), static_cast<float>(settings_.height)});
    body.SetPosition(sprite.position);
    body.SetSize(sprite.size);
    body.SetRotation(sprite.rotation);
    body.SetAnchorPoint(sprite.anchor);
    body.SetColor({sprite.color.x, sprite.color.y, sprite.color.z});
    body.SetAlpha(sprite.color.w);
    body.SetBlendMode(sprite.blendMode);
}

// -------------------------------------------------------
// 描画
// -------------------------------------------------------

void RenderTexture::BuildCameraViewProjection(const ViewProjection &source)
{
    // カメラの位置・向きはそのまま、縦横比だけ描画テクスチャに合わせる
    ViewProjection &vp = cameraViewProjection_;
    vp.translation_ = source.translation_;
    vp.eulerRotation_ = source.eulerRotation_;
    vp.quaternionRotation_ = source.quaternionRotation_;
    vp.isUseQuaternion_ = source.isUseQuaternion_;
    vp.fovAngleY_ = source.fovAngleY_;
    vp.nearZ_ = source.nearZ_;
    vp.farZ_ = source.farZ_;
    vp.aspectRatio = static_cast<float>(settings_.width) / static_cast<float>(settings_.height);
    vp.matWorld_ = source.matWorld_;
    vp.matView_ = source.matView_;
    vp.matProjection_ = MakePerspectiveFovMatrix(vp.fovAngleY_, vp.aspectRatio, vp.nearZ_, vp.farZ_);
}

void RenderTexture::Render(const ViewProjection &mainViewProjection, int viewIndex)
{
    if (!created_)
    {
        CreateTargets();
    }

    DirectXCommon *pDxCommon = DirectXCommon::GetInstance();
    ID3D12GraphicsCommandList *pCommandList = pDxCommon->GetCommandList().Get();

    // 描画先へ切り替える
    Transition(pCommandList, color_.Get(), colorState_, D3D12_RESOURCE_STATE_RENDER_TARGET);
    Transition(pCommandList, depth_.Get(), depthState_, D3D12_RESOURCE_STATE_DEPTH_WRITE);
    pCommandList->OMSetRenderTargets(1, &rtv_, false, &dsv_);
    const float clearColor[4] = {settings_.clearColor.x, settings_.clearColor.y, settings_.clearColor.z, settings_.clearColor.w};
    pCommandList->ClearRenderTargetView(rtv_, clearColor, 0, nullptr);
    pCommandList->ClearDepthStencilView(dsv_, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0, 0, nullptr);

    const D3D12_VIEWPORT viewport{0.0f, 0.0f, static_cast<float>(settings_.width), static_cast<float>(settings_.height), 0.0f, 1.0f};
    const D3D12_RECT scissor{0, 0, static_cast<LONG>(settings_.width), static_cast<LONG>(settings_.height)};
    pCommandList->RSSetViewports(1, &viewport);
    pCommandList->RSSetScissorRects(1, &scissor);
    SrvManager::GetInstance()->SetDescriptorHeap();

    // 映すカメラ（無ければメインのカメラをコードからの描画へ渡す）
    const ViewProjection *pViewProjection = &mainViewProjection;
    Camera *pCamera = settings_.cameraName.empty() ? nullptr : CameraManager::GetInstance()->Find(settings_.cameraName);
    if (pCamera)
    {
        BuildCameraViewProjection(pCamera->GetViewProjection());
        pViewProjection = &cameraViewProjection_;
    }

    // 3D とコードからの描画は、このビュー専用の定数バッファを使う
    if (viewIndex > 0)
    {
        RenderView::SetCurrent(viewIndex);
        if (pCamera)
        {
            if (settings_.drawSky && SkyBox::GetInstance()->IsReady())
            {
                SkyBox::GetInstance()->Draw(*pViewProjection);
            }
            if (settings_.drawObjects)
            {
                BaseObjectManager::GetInstance()->Draw(*pViewProjection);
            }
            if (settings_.drawParticles)
            {
                ParticleCSSpawner::GetInstance()->DrawGraphicsAllStages(*pViewProjection);
                ParticleEmitter::DrawAllForView(*pViewProjection);
            }
        }
        for (auto &[entryName, draw] : draws_)
        {
            if (draw)
            {
                draw(*pViewProjection);
            }
        }
        RenderView::SetCurrent(0);
    }

    // スプライト（描画順）
    for (auto &sprite : sprites_)
    {
        if (!sprite->visible || !sprite->sprite)
        {
            continue;
        }
        ApplySprite(*sprite);
        sprite->sprite->Draw();
    }

    // ポストエフェクトを掛けて結果へ書く
    Transition(pCommandList, color_.Get(), colorState_, D3D12_RESOURCE_STATE_GENERIC_READ);
    Transition(pCommandList, depth_.Get(), depthState_, DirectXCommon::kDepthReadState);
    offScreen_->SetCamera(pViewProjection->matView_, pViewProjection->matProjection_, pViewProjection->translation_,
                          LightGroup::GetInstance()->GetDirectionalLightDirection());
    offScreen_->SetApplyToneMap(settings_.toneMap);
    offScreen_->DrawWithoutCopy();
    Transition(pCommandList, depth_.Get(), depthState_, D3D12_RESOURCE_STATE_DEPTH_WRITE);

    pCommandList->RSSetViewports(1, &pDxCommon->GetRenderViewport());
    pCommandList->RSSetScissorRects(1, &pDxCommon->GetRenderScissorRect());
    hasRendered_ = true;
}

// -------------------------------------------------------
// 保存
// -------------------------------------------------------

json RenderTexture::ToJson() const
{
    json root = json::object();
    root["name"] = name_;
    root["width"] = settings_.width;
    root["height"] = settings_.height;
    root["clearColor"] = settings_.clearColor;
    root["active"] = settings_.active;
    root["camera"] = settings_.cameraName;
    root["drawSky"] = settings_.drawSky;
    root["drawObjects"] = settings_.drawObjects;
    root["drawParticles"] = settings_.drawParticles;
    root["toneMap"] = settings_.toneMap;

    json sprites = json::array();
    for (const auto &sprite : sprites_)
    {
        json s = json::object();
        s["name"] = sprite->name;
        s["texture"] = sprite->texturePath;
        s["position"] = sprite->position;
        s["size"] = sprite->size;
        s["rotation"] = sprite->rotation;
        s["anchor"] = sprite->anchor;
        s["color"] = sprite->color;
        s["blendMode"] = static_cast<int>(sprite->blendMode);
        s["visible"] = sprite->visible;
        sprites.push_back(std::move(s));
    }
    root["sprites"] = std::move(sprites);

    if (offScreen_)
    {
        root["effects"] = offScreen_->EffectsToJson();
    }
    return root;
}

void RenderTexture::FromJson(const json &source)
{
    if (!source.is_object())
    {
        return;
    }
    settings_.active = source.value("active", settings_.active);
    settings_.cameraName = source.value("camera", settings_.cameraName);
    settings_.drawSky = source.value("drawSky", settings_.drawSky);
    settings_.drawObjects = source.value("drawObjects", settings_.drawObjects);
    settings_.drawParticles = source.value("drawParticles", settings_.drawParticles);
    settings_.toneMap = source.value("toneMap", settings_.toneMap);

    // 大きさと背景色は描画先を作り直す（エフェクトは下で入れ直す）
    const uint32_t width = source.value("width", settings_.width);
    const uint32_t height = source.value("height", settings_.height);
    const Vector4 clearColor = source.contains("clearColor") ? source["clearColor"].get<Vector4>() : settings_.clearColor;
    if (width != settings_.width || height != settings_.height ||
        clearColor.x != settings_.clearColor.x || clearColor.y != settings_.clearColor.y ||
        clearColor.z != settings_.clearColor.z || clearColor.w != settings_.clearColor.w)
    {
        ReleaseTargets();
        settings_.width = std::clamp(width, kMinSize, kMaxSize);
        settings_.height = std::clamp(height, kMinSize, kMaxSize);
        settings_.clearColor = clearColor;
        CreateTargets();
    }

    // スプライトは置き換える
    for (auto &sprite : sprites_)
    {
        RenderTextureManager::GetInstance()->Retire(std::move(sprite->sprite));
    }
    sprites_.clear();
    if (const auto sprites = source.find("sprites"); sprites != source.end() && sprites->is_array())
    {
        for (const json &s : *sprites)
        {
            RenderTextureSprite *pSprite = AddSprite(s.value("name", std::string("Sprite")), s.value("texture", std::string("debug/white1x1.png")));
            if (s.contains("position"))
            {
                pSprite->position = s["position"].get<Vector2>();
            }
            if (s.contains("size"))
            {
                pSprite->size = s["size"].get<Vector2>();
            }
            pSprite->rotation = s.value("rotation", pSprite->rotation);
            if (s.contains("anchor"))
            {
                pSprite->anchor = s["anchor"].get<Vector2>();
            }
            if (s.contains("color"))
            {
                pSprite->color = s["color"].get<Vector4>();
            }
            pSprite->blendMode = static_cast<BlendMode>(s.value("blendMode", static_cast<int>(pSprite->blendMode)));
            pSprite->visible = s.value("visible", pSprite->visible);
            ApplySprite(*pSprite);
        }
    }

    if (const auto effects = source.find("effects"); effects != source.end() && offScreen_)
    {
        offScreen_->EffectsFromJson(*effects);
    }
}

} // namespace Hagine
