#include "SpriteEffect.h"
#include "RenderTextureManager.h"
#include <2d/Sprite.h>
#include <algorithm>
#include <cmath>
#include <graphics/pipeline/PipelineManager.h>

namespace Hagine {

namespace {
/// <summary>
/// 元の画像の大きさに倍率を掛けた描画先の一辺
/// </summary>
uint32_t ScaledLength(float length, float scale)
{
    const float scaled = std::round(std::abs(length) * scale);
    return static_cast<uint32_t>(std::clamp(scaled, static_cast<float>(RenderTexture::kMinSize),
                                            static_cast<float>(RenderTexture::kMaxSize)));
}
} // namespace

SpriteEffect::SpriteEffect(Sprite *pOwner)
    : pOwner_(pOwner)
{
    const Vector2 &textureSize = pOwner_->GetTexSize();
    target_ = std::make_unique<RenderTexture>(ScaledLength(textureSize.x, resolutionScale_),
                                              ScaledLength(textureSize.y, resolutionScale_),
                                              Vector4{0.0f, 0.0f, 0.0f, 0.0f});

    // 元の画像は描画先いっぱいにそのまま描く（色と反転はスプライト側で掛ける）
    pSource_ = target_->AddSprite("Source", pOwner_->GetTexturePath());
    pSource_->position = {0.0f, 0.0f};
    pSource_->anchor = {0.0f, 0.0f};
    pSource_->blendMode = BlendMode::None;

    RenderTextureManager::GetInstance()->AddSpriteEffect(this);
}

SpriteEffect::~SpriteEffect()
{
    RenderTextureManager::GetInstance()->RemoveSpriteEffect(this);
}

void SpriteEffect::SetResolutionScale(float scale)
{
    resolutionScale_ = std::clamp(scale, kMinScale, kMaxScale);
}

void SpriteEffect::FitSize()
{
    const Vector2 &textureSize = pOwner_->GetTexSize();
    target_->Resize(ScaledLength(textureSize.x, resolutionScale_), ScaledLength(textureSize.y, resolutionScale_));
}

void SpriteEffect::Render(const ViewProjection &mainViewProjection)
{
    // 前に描いてからスプライトが描かれていなければ描き直さない
    if (!used_ && target_->HasRendered())
    {
        return;
    }
    used_ = false;

    FitSize();

    // 元の画像・切り出し範囲・UV をスプライトに合わせる
    if (pSource_->texturePath != pOwner_->GetTexturePath())
    {
        target_->SetSpriteTexture(*pSource_, pOwner_->GetTexturePath());
    }
    const RenderTextureSettings &settings = target_->GetSettings();
    pSource_->size = {static_cast<float>(settings.width), static_cast<float>(settings.height)};
    Sprite &body = *pSource_->sprite;
    body.SetTexLeftTop(pOwner_->GetTexLeftTop());
    body.SetTexSize(pOwner_->GetTexSize());
    body.SetUVPosition(pOwner_->GetUVPosition());
    body.SetUVSize(pOwner_->GetUVSize());
    body.SetUVRotate(pOwner_->GetUVRotate());

    target_->Render(mainViewProjection, 0);
}

json SpriteEffect::ToJson() const
{
    json root = json::object();
    root["scale"] = resolutionScale_;
    root["effects"] = target_->GetOffScreen()->EffectsToJson();
    return root;
}

void SpriteEffect::FromJson(const json &source)
{
    if (!source.is_object())
    {
        return;
    }
    SetResolutionScale(source.value("scale", resolutionScale_));
    if (const auto effects = source.find("effects"); effects != source.end())
    {
        target_->GetOffScreen()->EffectsFromJson(*effects);
    }
}

} // namespace Hagine
