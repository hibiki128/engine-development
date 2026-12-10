#include "EventManager.h"
#include "collider/CollisionManager.h"
#include "data/DataHandler.h"
#include <algorithm>
#include <unordered_set>

namespace Hagine {
namespace {

const Vector4 kIdleColor = {0.35f, 0.85f, 0.55f, 1.0f};    // 待機中の線の色
const Vector4 kInsideColor = {1.0f, 0.5f, 0.15f, 1.0f};    // 中にいる間の線の色
const Vector4 kOffColor = {0.5f, 0.5f, 0.5f, 1.0f};        // 判定しない間の線の色
const Vector4 kSelectedColor = {1.0f, 0.82f, 0.15f, 1.0f}; // 選択中の線の色

} // namespace

EventManager *EventManager::GetInstance()
{
    static EventManager instance;
    return &instance;
}

bool EventManager::IsEntered(const std::string &name) const
{
    const EventTrigger *pTrigger = Find(name);
    return pTrigger && pTrigger->IsEntered();
}

bool EventManager::IsInside(const std::string &name) const
{
    const EventTrigger *pTrigger = Find(name);
    return pTrigger && pTrigger->IsInside();
}

bool EventManager::IsExited(const std::string &name) const
{
    const EventTrigger *pTrigger = Find(name);
    return pTrigger && pTrigger->IsExited();
}

void EventManager::SetOnEnter(const std::string &name, Callback callback)
{
    onEnter_[name] = std::move(callback);
}

void EventManager::SetOnExit(const std::string &name, Callback callback)
{
    onExit_[name] = std::move(callback);
}

void EventManager::SetEnabled(const std::string &name, bool enabled)
{
    if (EventTrigger *pTrigger = Find(name))
    {
        pTrigger->SetEnabled(enabled);
    }
}

void EventManager::Reset(const std::string &name)
{
    if (EventTrigger *pTrigger = Find(name))
    {
        pTrigger->Reset();
    }
}

EventTrigger *EventManager::Find(const std::string &name) const
{
    for (const std::unique_ptr<EventTrigger> &trigger : triggers_)
    {
        if (trigger->GetName() == name)
        {
            return trigger.get();
        }
    }
    return nullptr;
}

void EventManager::Update()
{
    // 全イベントを判定してから呼ぶ処理を実行
    std::vector<FiredEvent> fired;
    for (std::unique_ptr<EventTrigger> &trigger : triggers_)
    {
        UpdateTrigger(*trigger, fired);
    }

    for (const FiredEvent &event : fired)
    {
        const std::unordered_map<std::string, Callback> &callbacks = event.isEnter ? onEnter_ : onExit_;
        const auto it = callbacks.find(event.name);
        if (it == callbacks.end() || !it->second)
        {
            continue;
        }
        const Callback callback = it->second;
        callback(event.pOther);
    }
}

void EventManager::UpdateTrigger(EventTrigger &trigger, std::vector<FiredEvent> &outFired)
{
    trigger.isEntered_ = false;
    trigger.isExited_ = false;
    trigger.UpdateCollider();

    // 判定しない間は中の記録を破棄
    if (!trigger.isEnabled_ || (trigger.isOnce_ && trigger.hasFired_))
    {
        trigger.inside_.clear();
        return;
    }

    // 反応するタグのコライダーと重なりを判定
    CollisionManager *pCollision = CollisionManager::GetInstance();
    ColliderBase *pPrevious = trigger.inside_.empty() ? nullptr : *trigger.inside_.begin();
    bool isPreviousAlive = false;
    std::unordered_set<ColliderBase *> hits;
    for (const std::string &tag : trigger.mask_)
    {
        for (ColliderBase *pOther : pCollision->GetCollidersWithTag(tag))
        {
            if (pOther == pPrevious)
            {
                isPreviousAlive = true;
            }
            if (pOther->IsEnabled() && pCollision->TestOverlap(trigger.collider_.get(), pOther))
            {
                hits.insert(pOther);
            }
        }
    }

    // 入った・出たの判定
    const bool wasInside = !trigger.inside_.empty();
    const bool isInside = !hits.empty();
    if (!wasInside && isInside)
    {
        trigger.isEntered_ = true;
        trigger.hasFired_ = true;
        outFired.push_back({trigger.name_, true, *hits.begin()});
    }
    else if (wasInside && !isInside)
    {
        trigger.isExited_ = true;
        outFired.push_back({trigger.name_, false, isPreviousAlive ? pPrevious : nullptr});
    }
    trigger.inside_ = std::move(hits);
}

void EventManager::Clear()
{
#ifdef USE_IMGUI
    UnregisterAllGizmo();
    pSelected_ = nullptr;
    pPendingDelete_ = nullptr;
    pRenameTarget_ = nullptr;
#endif // USE_IMGUI
    triggers_.clear();
    onEnter_.clear();
    onExit_.clear();
}

void EventManager::DebugDraw(const ViewProjection &viewProjection)
{
#ifdef USE_IMGUI
    // 編集の反映
    ProcessPendingEdits();
    if (!isVisible_)
    {
        return;
    }

    // 中にいる > 選択中 > 判定しない > 待機中 の順で色を決定
    for (std::unique_ptr<EventTrigger> &trigger : triggers_)
    {
        Vector4 color = kIdleColor;
        if (trigger->IsInside())
        {
            color = kInsideColor;
        }
        else if (trigger.get() == pSelected_)
        {
            color = kSelectedColor;
        }
        else if (!trigger->IsEnabled() || (trigger->IsOnce() && trigger->HasFired()))
        {
            color = kOffColor;
        }
        trigger->DebugDraw(viewProjection, color);
    }
#else
    (void)viewProjection;
#endif // USE_IMGUI
}

nlohmann::json EventManager::ToJson() const
{
    json data = json::array();
    for (const std::unique_ptr<EventTrigger> &trigger : triggers_)
    {
        data.push_back(trigger->ToJson());
    }
    return data;
}

void EventManager::FromJson(const nlohmann::json &data)
{
#ifdef USE_IMGUI
    // 選択を名前で控えてからギズモの登録を解除
    const std::string selectedName = pSelected_ ? pSelected_->GetName() : std::string();
    UnregisterAllGizmo();
    pSelected_ = nullptr;
    pPendingDelete_ = nullptr;
    pRenameTarget_ = nullptr;
#endif // USE_IMGUI

    // 範囲を作り直し（呼ぶ処理は維持）
    triggers_.clear();
    if (data.is_array())
    {
        for (const json &item : data)
        {
            const std::string name = item.is_object() ? item.value("name", std::string()) : std::string();
            if (name.empty() || Find(name))
            {
                continue;
            }
            std::unique_ptr<EventTrigger> trigger = std::make_unique<EventTrigger>(name);
            trigger->FromJson(item);
            triggers_.push_back(std::move(trigger));
        }
    }

#ifdef USE_IMGUI
    pSelected_ = Find(selectedName);
    isGizmoDirty_ = true;
    SyncGizmo();
#endif // USE_IMGUI
}

std::string EventManager::MakeUniqueName(const std::string &baseName) const
{
    if (!Find(baseName))
    {
        return baseName;
    }
    for (int i = 1;; ++i)
    {
        const std::string name = baseName + "_" + std::to_string(i);
        if (!Find(name))
        {
            return name;
        }
    }
}
} // namespace Hagine
