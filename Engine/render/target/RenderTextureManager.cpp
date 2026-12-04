#include "RenderTextureManager.h"
#include "SpriteEffect.h"
#include <algorithm>
#include <debug/log/Logger.h>
#include <particle/ParticleEmitter.h>
#include <render/RenderView.h>
#include <render/SceneViewRenderer.h>

namespace Hagine {

RenderTextureManager *RenderTextureManager::GetInstance()
{
    static RenderTextureManager instance;
    return &instance;
}

RenderTexture *RenderTextureManager::Create(const std::string &name, uint32_t width, uint32_t height)
{
    if (name.empty())
    {
        return nullptr;
    }
    if (RenderTexture *pExisting = Find(name))
    {
        return pExisting;
    }
    targets_.push_back(std::make_unique<RenderTexture>(name, width, height));
    return targets_.back().get();
}

RenderTexture *RenderTextureManager::Find(const std::string &name)
{
    for (auto &target : targets_)
    {
        if (target->GetName() == name)
        {
            return target.get();
        }
    }
    return nullptr;
}

void RenderTextureManager::Remove(const std::string &name)
{
    auto it = std::find_if(targets_.begin(), targets_.end(), [&name](const auto &t) { return t->GetName() == name; });
    if (it != targets_.end())
    {
        targets_.erase(it);
    }
}

bool RenderTextureManager::Rename(const std::string &from, const std::string &to)
{
    if (to.empty() || from == to || Find(to))
    {
        return false;
    }
    RenderTexture *pTarget = Find(from);
    if (!pTarget)
    {
        return false;
    }
    pTarget->Rename(to);
    return true;
}

void RenderTextureManager::Clear()
{
    targets_.clear();
}

std::vector<std::string> RenderTextureManager::GetNames() const
{
    std::vector<std::string> names;
    names.reserve(targets_.size());
    for (const auto &target : targets_)
    {
        names.push_back(target->GetName());
    }
    return names;
}

void RenderTextureManager::TickRetired()
{
    for (RetiredEntry &entry : retired_)
    {
        --entry.framesLeft;
    }
    std::erase_if(retired_, [](const RetiredEntry &entry) { return entry.framesLeft <= 0; });
}

void RenderTextureManager::RenderAll(const ViewProjection &mainViewProjection)
{
    TickRetired();

    bool anyCamera = false;
    int nextView = RenderView::kFirstRenderTextureView;
    for (auto &target : targets_)
    {
        if (!target->GetSettings().active && target->HasRendered())
        {
            continue;
        }

        int viewIndex = 0;
        if (target->NeedsView())
        {
            if (nextView < RenderView::kMaxViews)
            {
                viewIndex = nextView++;
                anyCamera = anyCamera || target->GetSettings().followScreen || !target->GetSettings().cameraName.empty();
            }
            else if (!warnedViewShortage_)
            {
                Logger::Warn("[RenderTexture] カメラ・コードからの描画を使う描画テクスチャが多すぎます（1フレーム " +
                             std::to_string(RenderView::kRenderTextureViewCount) + " 個まで）: " + target->GetName());
                warnedViewShortage_ = true;
            }
        }

        // 粒の深度の代わり（一番奥）を用意しておく
        if (viewIndex > 0 && target->GetSettings().drawParticles)
        {
            SceneViewRenderer::GetInstance()->EnsureFarDepth();
        }
        target->Render(mainViewProjection, viewIndex);
    }

    // スプライトのポストエフェクト（描画テクスチャの後）
    for (SpriteEffect *pEffect : spriteEffects_)
    {
        pEffect->Render(mainViewProjection);
    }

    // GPU パーティクルの間引きを止めるか（次のフレームの Compute で見る）
    RenderView::SetRenderTextureViewsActive(anyCamera);

#ifndef USE_IMGUI
    // CPU パーティクルの描画済みの印を消す（カメラビュー窓が無い構成）
    ParticleEmitter::ClearDrawnMarks();
#endif // USE_IMGUI
}

json RenderTextureManager::ToJson() const
{
    json list = json::array();
    for (const auto &target : targets_)
    {
        list.push_back(target->ToJson());
    }
    return list;
}

int RenderTextureManager::FromJson(const json &source)
{
    if (!source.is_array())
    {
        return 0;
    }
    int count = 0;
    for (const json &item : source)
    {
        const std::string name = item.value("name", std::string());
        if (name.empty())
        {
            continue;
        }
        RenderTexture *pTarget = Create(name, item.value("width", 512u), item.value("height", 512u));
        if (pTarget)
        {
            pTarget->FromJson(item);
            ++count;
        }
    }
    return count;
}

void RenderTextureManager::AddSpriteEffect(SpriteEffect *pEffect)
{
    if (pEffect && std::find(spriteEffects_.begin(), spriteEffects_.end(), pEffect) == spriteEffects_.end())
    {
        spriteEffects_.push_back(pEffect);
    }
}

void RenderTextureManager::RemoveSpriteEffect(SpriteEffect *pEffect)
{
    std::erase(spriteEffects_, pEffect);
}

void RenderTextureManager::Finalize()
{
    targets_.clear();
    retired_.clear();
    spriteEffects_.clear();
    finalized_ = true;
}

} // namespace Hagine
