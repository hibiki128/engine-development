#include "PlayModeManager.h"
#ifdef USE_IMGUI
#include "SpriteManager.h"
#include <event/EventManager.h>
#include <format>
#include <imgui.h>
#include <light/LightGroup.h>
#include <object/base/BaseObjectManager.h>
#include <object/group/ObjectGroupManager.h>
#include <scene/SceneManager.h>
#include <scene/ScenePoseTracker.h>
#include <utility/debug/imgui/widget/ConfirmDialog.h>
#include <utility/debug/imgui/widget/DebugUIHelper.h>
#include <utility/debug/imgui/widget/ImGuiExtras.h>
#include <utility/debug/imgui/widget/ImGuiNotification.h>

namespace Hagine {
namespace {

// 今の状態にだけある物へ削除の指示を足したスナップショットを作成
nlohmann::json MergeRemovals(const nlohmann::json &baseline, const nlohmann::json &current)
{
    nlohmann::json merged = baseline;
    if (!merged.is_object() || !current.is_object())
    {
        return merged;
    }
    for (auto it = current.begin(); it != current.end(); ++it)
    {
        if (!merged.contains(it.key()))
        {
            merged[it.key()] = nullptr;
        }
    }
    return merged;
}

} // namespace

void PlayModeManager::CaptureBaseline()
{
    objectBaseline_ = BaseObjectManager::GetInstance()->CaptureUndoState();
    spriteBaseline_ = SpriteManager::GetInstance()->CaptureUndoState();
    lightBaseline_ = LightGroup::GetInstance()->CaptureUndoState();
    groupBaseline_ = ObjectGroupManager::GetInstance()->CaptureState();
    eventBaseline_ = EventManager::GetInstance()->ToJson();
    hasBaseline_ = true;
}

void PlayModeManager::OnSceneChanged()
{
    // 前のシーンの状態を破棄
    objectBaseline_ = nlohmann::json::object();
    spriteBaseline_ = nlohmann::json::object();
    lightBaseline_ = nlohmann::json::object();
    groupBaseline_ = nlohmann::json::array();
    eventBaseline_ = nlohmann::json::array();
    hasBaseline_ = false;

    // 再生中へ戻す
    state_ = State::Playing;
    stepRequested_ = false;
}

void PlayModeManager::RestoreBaseline()
{
    if (!hasBaseline_)
    {
        return;
    }
    BaseObjectManager *objectManager = BaseObjectManager::GetInstance();
    SpriteManager *spriteManager = SpriteManager::GetInstance();
    LightGroup *lightGroup = LightGroup::GetInstance();

    // 余分な物へ削除の指示を付けて適用
    objectManager->RestoreUndoState(MergeRemovals(objectBaseline_, objectManager->CaptureUndoState()));
    spriteManager->RestoreUndoState(MergeRemovals(spriteBaseline_, spriteManager->CaptureUndoState()));
    lightGroup->RestoreUndoState(MergeRemovals(lightBaseline_, lightGroup->CaptureUndoState()));
    ObjectGroupManager::GetInstance()->FromJson(groupBaseline_);
    EventManager::GetInstance()->FromJson(eventBaseline_);
}

void PlayModeManager::Play()
{
    if (state_ == State::Playing)
    {
        return;
    }
    // 停止中からの再生だけ状態を控える
    if (state_ == State::Editing)
    {
        CaptureBaseline();
    }
    state_ = State::Playing;
    stepRequested_ = false;
    ImGuiNotification::Post("再生", {0.45f, 0.68f, 0.52f, 1.0f});
}

void PlayModeManager::Pause()
{
    if (state_ != State::Playing)
    {
        return;
    }
    state_ = State::Paused;
    stepRequested_ = false;
    ImGuiNotification::Post("一時停止", {0.80f, 0.72f, 0.42f, 1.0f});
}

void PlayModeManager::StepOnce()
{
    // 一時停止してから1フレーム進める
    if (state_ == State::Playing)
    {
        state_ = State::Paused;
    }
    stepRequested_ = true;
}

void PlayModeManager::RequestStop()
{
    if (state_ == State::Editing)
    {
        return;
    }
    ConfirmDialog::AskRevert("再生前の状態へ戻して停止しますか？", "停止", [this] { Stop(); });
}

void PlayModeManager::Stop()
{
    if (state_ == State::Editing)
    {
        return;
    }
    state_ = State::Editing;
    stepRequested_ = false;

    // 再生を押していなければ今の状態を控え、エディタで動かしていない物はシーン開始時の姿勢へ戻す
    if (!hasBaseline_)
    {
        CaptureBaseline();
        ScenePoseTracker::GetInstance()->ApplyStartPosesByName(objectBaseline_);
    }

    // シーンを作り直してから控えた状態を適用
    if (!SceneManager::GetInstance()->RequestSceneRebuild([this] { RestoreBaseline(); }))
    {
        RestoreBaseline();
    }

    ImGuiNotification::Post("停止（再生前の状態へ戻しました）", {0.42f, 0.66f, 0.68f, 1.0f});
}

void PlayModeManager::EndFrame()
{
    // コマ送りを消費
    stepRequested_ = false;
}

void PlayModeManager::DrawToolbar()
{
    const bool isPlaying = (state_ == State::Playing);
    const bool isEditing = (state_ == State::Editing);

    // 再生中は緑
    ImGui::PushStyleColor(ImGuiCol_Button,
                          isPlaying ? DebugTheme::kBgGreen : ImGui::GetStyle().Colors[ImGuiCol_Button]);
    if (ImGui::Button(isPlaying ? "再生中" : "再生"))
    {
        Play();
    }
    ImGui::PopStyleColor();
    ImGui::SetItemTooltip("再生");

    ImGui::SameLine();
    ImGui::BeginDisabled(!isPlaying);
    if (ImGui::Button("一時停止"))
    {
        Pause();
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("一時停止");

    ImGui::SameLine();
    ImGui::BeginDisabled(isPlaying);
    if (ImGui::Button("コマ送り"))
    {
        StepOnce();
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("1フレーム進める");

    ImGui::SameLine();
    ImGui::BeginDisabled(isEditing);
    if (ImGui::Button("停止"))
    {
        RequestStop();
    }
    ImGui::EndDisabled();
    ImGui::SetItemTooltip("再生前の状態へ戻す");

    // 停止で作り直した時間
    SceneManager *sceneManager = SceneManager::GetInstance();
    if (sceneManager->HasRebuildMeasurement())
    {
        const float milliseconds = sceneManager->GetLastRebuildMilliseconds();
        ImGui::SameLine();
        ImGui::PushStyleColor(ImGuiCol_Text, milliseconds > 100.0f ? DebugTheme::kAccentOrange : DebugTheme::kTextDim);
        ImGui::TextUnformatted(std::format("作り直し {:.1f} ms", milliseconds).c_str());
        ImGui::PopStyleColor();
        ImGui::SetItemTooltip("直近の停止でシーンを作り直した時間");
    }

    ImGui::SameLine();
    const char *label = isPlaying ? "再生中" : (state_ == State::Paused ? "一時停止" : "停止中");
    const ImVec4 stateColor = isPlaying ? DebugTheme::kAccentGreen
                                        : (state_ == State::Paused ? DebugTheme::kAccentYellow
                                                                   : DebugTheme::kTextDim);
    StatusBadge(label, stateColor);

    // 再生中だけ回るスピナー
    if (isPlaying)
    {
        ImGui::SameLine();
        // 行の中心へ合わせる
        const float frameHeight = ImGui::GetFrameHeight();
        const float radius = frameHeight * 0.30f;
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + (frameHeight * 0.5f - radius));
        ImSpinner::SpinnerAng("##playspin", radius, radius * 0.45f,
                              ImColor(stateColor), ImColor(0.0f, 0.0f, 0.0f, 0.0f), 5.0f, IM_PI * 1.4f);
    }
}
} // namespace Hagine
#endif // USE_IMGUI
