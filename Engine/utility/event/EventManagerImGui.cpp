#include "EventManager.h"
#ifdef USE_IMGUI
#include "collider/ColliderBase.h"
#include "collider/ColliderTagManager.h"
#include "utility/debug/imgui/gizmo/ImGuizmoManager.h"
#include <algorithm>
#include <imgui.h>
#include <imgui_stdlib.h>
#include <numbers>
#include <scene/SceneSerializer.h>
#include <set>

namespace Hagine {
namespace {

constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f; // 度からラジアンへの変換
constexpr float kRadToDeg = 180.0f / std::numbers::pi_v<float>; // ラジアンから度への変換
constexpr const char *kDefaultName = "Event";                   // 追加したイベントの名前
constexpr float kListHeight = 140.0f;                           // 一覧の高さ
constexpr int kTagsPerRow = 3;                                  // 反応するタグを1行に並べる数
constexpr float kWindowWidth = 420.0f;                          // 初めて開くときの窓の幅
constexpr float kWindowHeight = 560.0f;                         // 初めて開くときの窓の高さ
constexpr float kWindowMargin = 80.0f;                          // 初めて開くときのメイン画面の端からの距離

} // namespace

void EventManager::DrawWindow()
{
    if (!isWindowOpen_)
    {
        return;
    }

    // 初めて開くときはメイン画面の中に配置
    const ImGuiViewport *pViewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(ImVec2(pViewport->WorkPos.x + kWindowMargin, pViewport->WorkPos.y + kWindowMargin), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(kWindowWidth, kWindowHeight), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("イベント", &isWindowOpen_))
    {
        DrawImGui();
    }
    ImGui::End();
}

void EventManager::DrawImGui()
{
    ProcessPendingEdits();
    FollowGizmoSelection();

    // 全体の操作
    ImGui::Checkbox("範囲を表示", &isVisible_);
    ImGui::SameLine();
    if (ImGui::Button("追加"))
    {
        AddTrigger();
    }
    ImGui::SameLine();
    if (ImGui::Button("シーンを保存"))
    {
        SceneSerializer::GetInstance()->RequestSaveCurrentScene();
    }

    // 一覧
    ImGui::SeparatorText("一覧");
    if (ImGui::BeginChild("##EventList", ImVec2(0.0f, kListHeight), ImGuiChildFlags_Borders))
    {
        for (std::unique_ptr<EventTrigger> &trigger : triggers_)
        {
            ImGui::PushID(trigger.get());
            const std::string label = trigger->IsInside() ? trigger->GetName() + "（中）" : trigger->GetName();
            if (ImGui::Selectable(label.c_str(), trigger.get() == pSelected_))
            {
                pSelected_ = trigger.get();
                ImGuizmoManager::GetInstance()->SelectOnly(GizmoName(trigger->GetName()));
            }
            ImGui::PopID();
        }
        if (triggers_.empty())
        {
            ImGui::TextDisabled("なし");
        }
    }
    ImGui::EndChild();

    // 詳細
    if (pSelected_)
    {
        ImGui::SeparatorText("詳細");
        DrawTriggerDetail(*pSelected_);
    }
}

void EventManager::DrawTriggerDetail(EventTrigger &trigger)
{
    ImGui::PushID(&trigger);

    // 名前
    if (pRenameTarget_ != &trigger)
    {
        renameBuffer_ = trigger.name_;
        pRenameTarget_ = &trigger;
    }
    ImGui::InputText("名前", &renameBuffer_);
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
        Rename(trigger, renameBuffer_);
    }

    ImGui::Checkbox("有効", &trigger.isEnabled_);
    ImGui::SameLine();
    ImGui::Checkbox("一度だけ", &trigger.isOnce_);

    // 形
    const char *shapeNames[] = {"箱", "球"};
    int shape = static_cast<int>(trigger.shape_);
    if (ImGui::Combo("形", &shape, shapeNames, IM_ARRAYSIZE(shapeNames)))
    {
        trigger.SetShape(static_cast<EventShape>(shape));
        isGizmoDirty_ = true;
    }

    // 位置・回転・大きさ
    ImGui::DragFloat3("位置", &trigger.position_.x, 0.05f);
    if (trigger.shape_ == EventShape::Box)
    {
        Vector3 degrees = trigger.rotation_ * kRadToDeg;
        if (ImGui::DragFloat3("回転", &degrees.x, 0.5f))
        {
            trigger.rotation_ = degrees * kDegToRad;
        }
        ImGui::DragFloat3("大きさ", &trigger.size_.x, 0.05f, 0.01f, 10000.0f);
    }
    else
    {
        ImGui::DragFloat("半径", &trigger.radius_, 0.05f, 0.01f, 10000.0f);
    }

    DrawMaskEditor(trigger);

    // 状態
    ImGui::SeparatorText("状態");
    if (trigger.IsInside())
    {
        ImGui::TextUnformatted("中にいる");
    }
    else if (trigger.HasFired())
    {
        ImGui::TextUnformatted("発動済み");
    }
    else
    {
        ImGui::TextUnformatted("待機中");
    }
    ImGui::SameLine();
    if (ImGui::SmallButton("リセット"))
    {
        trigger.Reset();
    }

    ImGui::Spacing();
    if (ImGui::Button("削除"))
    {
        pPendingDelete_ = &trigger;
    }

    ImGui::PopID();
}

void EventManager::DrawMaskEditor(EventTrigger &trigger)
{
    ImGui::SeparatorText("反応するタグ");

    // 登録済みのタグと、設定済みで未登録のタグを名前順に表示
    std::set<std::string> tags(trigger.mask_.begin(), trigger.mask_.end());
    for (const std::string &tag : ColliderTagManager::GetInstance()->GetAllTags())
    {
        tags.insert(tag);
    }

    int column = 0;
    for (const std::string &tag : tags)
    {
        if (column % kTagsPerRow != 0)
        {
            ImGui::SameLine();
        }
        bool isOn = trigger.mask_.contains(tag);
        if (ImGui::Checkbox(tag.c_str(), &isOn))
        {
            if (isOn)
            {
                trigger.AddMask(tag);
            }
            else
            {
                trigger.RemoveMask(tag);
            }
        }
        ++column;
    }
    if (trigger.mask_.empty())
    {
        ImGui::TextDisabled("タグ未設定");
    }
}

void EventManager::AddTrigger()
{
    std::unique_ptr<EventTrigger> trigger = std::make_unique<EventTrigger>(MakeUniqueName(kDefaultName));
    pSelected_ = trigger.get();
    triggers_.push_back(std::move(trigger));

    // ギズモで選んだ状態にする
    isGizmoDirty_ = true;
    SyncGizmo();
    ImGuizmoManager::GetInstance()->SelectOnly(GizmoName(pSelected_->GetName()));
}

void EventManager::Rename(EventTrigger &trigger, const std::string &newName)
{
    if (newName.empty() || newName == trigger.name_)
    {
        renameBuffer_ = trigger.name_;
        return;
    }
    trigger.name_ = MakeUniqueName(newName);
    trigger.collider_->SetName(trigger.name_);
    renameBuffer_ = trigger.name_;
    isGizmoDirty_ = true;
}

void EventManager::FollowGizmoSelection()
{
    ImGuizmoManager *pGizmo = ImGuizmoManager::GetInstance();
    for (const auto &[gizmoName, pTrigger] : gizmoEntries_)
    {
        if (pGizmo->IsSelected(gizmoName))
        {
            pSelected_ = pTrigger;
            return;
        }
    }
}

void EventManager::ProcessPendingEdits()
{
    // 削除の予約
    if (pPendingDelete_)
    {
        const auto it = std::find_if(triggers_.begin(), triggers_.end(),
                                     [this](const std::unique_ptr<EventTrigger> &trigger) { return trigger.get() == pPendingDelete_; });
        if (it != triggers_.end())
        {
            if (pSelected_ == pPendingDelete_)
            {
                pSelected_ = nullptr;
            }
            if (pRenameTarget_ == pPendingDelete_)
            {
                pRenameTarget_ = nullptr;
            }
            triggers_.erase(it);
            isGizmoDirty_ = true;
        }
        pPendingDelete_ = nullptr;
    }
    SyncGizmo();
}

void EventManager::SyncGizmo()
{
    if (!isGizmoDirty_)
    {
        return;
    }
    isGizmoDirty_ = false;

    // 選択を控えてから登録し直し
    ImGuizmoManager *pGizmo = ImGuizmoManager::GetInstance();
    std::vector<const EventTrigger *> selected;
    for (const auto &[gizmoName, pTrigger] : gizmoEntries_)
    {
        if (pGizmo->IsSelected(gizmoName))
        {
            selected.push_back(pTrigger);
        }
    }
    UnregisterAllGizmo();

    for (std::unique_ptr<EventTrigger> &trigger : triggers_)
    {
        EventTrigger *pTrigger = trigger.get();
        const std::string gizmoName = GizmoName(pTrigger->name_);
        const bool isBox = pTrigger->shape_ == EventShape::Box;
        pGizmo->AddTarget(gizmoName, &pTrigger->position_, isBox ? &pTrigger->rotation_ : nullptr, isBox ? &pTrigger->size_ : nullptr, true,
                          [this, pTrigger]() { DrawTriggerDetail(*pTrigger); });
        pGizmo->SetCategory(gizmoName, GizmoCategory::Object);
        pGizmo->SetSceneIcon(gizmoName, false);
        gizmoEntries_.emplace_back(gizmoName, pTrigger);
    }

    // 控えた選択を戻す
    for (const auto &[gizmoName, pTrigger] : gizmoEntries_)
    {
        if (std::find(selected.begin(), selected.end(), pTrigger) != selected.end())
        {
            pGizmo->AddToSelection(gizmoName);
        }
    }
}

void EventManager::UnregisterAllGizmo()
{
    ImGuizmoManager *pGizmo = ImGuizmoManager::GetInstance();
    for (const auto &[gizmoName, pTrigger] : gizmoEntries_)
    {
        pGizmo->RemoveTarget(gizmoName);
    }
    gizmoEntries_.clear();
}
} // namespace Hagine
#endif // USE_IMGUI
