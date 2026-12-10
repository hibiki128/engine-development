#define NOMINMAX
#include "CameraManager.h"
#include "frame/Frame.h"
#include <algorithm>
#include <attachment/AttachmentManager.h>
#include <nlohmann/json.hpp>
#ifdef USE_IMGUI
#include <imgui.h>
#include "utility/debug/imgui/widget/ConfirmDialog.h"
#include "utility/debug/imgui/widget/DebugUIHelper.h"
#include <icon/IconsFontAwesome5.h>
#endif // USE_IMGUI

namespace Hagine {

void CameraManager::Finalize()
{
    Clear();
    blendedCamera_.reset();
    blendFromSnapshot_.reset();
    outputCamera_.reset();
}

Camera *CameraManager::Create(const std::string &name)
{
    auto it = cameras_.find(name);
    if (it != cameras_.end())
    {
        return it->second.get(); // 同名は既存を返す
    }

    auto camera = std::make_unique<Camera>();
    camera->Initialize(name);
    Camera *pCamera = camera.get();
    cameras_[name] = std::move(camera);

    // 描画へ渡す出力用カメラ（アドレス固定。最初の生成時に1度だけ作成）
    if (!outputCamera_)
    {
        outputCamera_ = std::make_unique<Camera>();
        outputCamera_->Initialize("__output__");
    }

    // 最初の1台を自動でアクティブに設定
    if (!pActiveCamera_)
    {
        AssignActive(pCamera);
        selectedName_ = name;
        RefreshOutput(); // 出力用カメラへ反映
    }
    // 親子付けの対象へ登録
    SyncAttachTargets();
    return pCamera;
}

Camera *CameraManager::Find(const std::string &name)
{
    auto it = cameras_.find(name);
    return (it != cameras_.end()) ? it->second.get() : nullptr;
}

void CameraManager::Remove(const std::string &name)
{
    auto it = cameras_.find(name);
    if (it == cameras_.end())
    {
        return;
    }
    Camera *pCamera = it->second.get();
    // 破棄するカメラへの参照を解除
    if (pActiveCamera_ == pCamera)
    {
        pActiveCamera_ = nullptr;
    }
    if (pBlendToCamera_ == pCamera || pBlendFromCamera_ == pCamera)
    {
        blending_ = false;
        pBlendFromCamera_ = nullptr;
        pBlendToCamera_ = nullptr;
    }
    cameras_.erase(it);
    SyncAttachTargets();

    // アクティブが消えたら残りのカメラを有効化
    if (!pActiveCamera_ && !cameras_.empty())
    {
        AssignActive(cameras_.begin()->second.get());
        selectedName_ = cameras_.begin()->first;
    }
}

void CameraManager::Clear()
{
    AttachmentManager::GetInstance()->UnregisterKind(AttachKind::Camera);
    cameras_.clear();
    pActiveCamera_ = nullptr;
    pBlendFromCamera_ = nullptr;
    pBlendToCamera_ = nullptr;
    blending_ = false;
    blendTime_ = 0.0f;
    blendDuration_ = 0.0f;
    selectedName_.clear();
    savedActiveName_.clear();
}

void CameraManager::SetActive(const std::string &name)
{
    SetActive(Find(name));
}

void CameraManager::SetActive(Camera *pCamera)
{
    if (!pCamera)
    {
        return;
    }
    AssignActive(pCamera);
    selectedName_ = pCamera->GetName();
    // 切り替え途中の補間を破棄
    blending_ = false;
    pBlendFromCamera_ = nullptr;
    pBlendToCamera_ = nullptr;
    RefreshOutput();
}

void CameraManager::BlendTo(const std::string &name, float duration, EasingType easing)
{
    BlendTo(Find(name), duration, easing);
}

void CameraManager::BlendTo(Camera *pCamera, float duration, EasingType easing)
{
    if (!pCamera || pCamera == pActiveCamera_)
    {
        return;
    }
    // 現在のカメラか時間が無ければ即切り替え
    if (!pActiveCamera_ || duration <= 0.0f)
    {
        SetActive(pCamera);
        return;
    }

    if (!blendedCamera_)
    {
        blendedCamera_ = std::make_unique<Camera>();
        blendedCamera_->Initialize("__blend__");
    }
    if (!blendFromSnapshot_)
    {
        blendFromSnapshot_ = std::make_unique<Camera>();
        blendFromSnapshot_->Initialize("__blendFrom__");
    }
    // 切り替え元を今の見た目で固定（補間中なら補間結果を始点に使用）
    blendFromSnapshot_->CopyStateFrom(blending_ ? *blendedCamera_ : *pActiveCamera_);

    pBlendFromCamera_ = blendFromSnapshot_.get();
    pBlendToCamera_ = pCamera;
    blendDuration_ = duration;
    blendTime_ = 0.0f;
    blendRate_ = 0.0f;
    blendEasing_ = easing;
    blending_ = true;
    selectedName_ = pCamera->GetName();
}

void CameraManager::Update()
{
    if (cameras_.empty())
    {
        return; // カメラを使っていないシーン
    }

    // 全カメラを更新（アクティブでないカメラも含む）
    for (auto &[name, camera] : cameras_)
    {
        camera->Update();
    }
    SyncAttachTargets();

    if (blending_)
    {
        blendTime_ += Frame::DeltaTime();
        const float duration = (std::max)(blendDuration_, 0.0001f);
        if (blendTime_ >= duration)
        {
            // 補間終了、切り替え先をアクティブに設定
            Camera *pTo = pBlendToCamera_;
            blending_ = false;
            pBlendFromCamera_ = nullptr;
            pBlendToCamera_ = nullptr;
            AssignActive(pTo);
        }
        else
        {
            // 時間をクランプ
            const float time = std::clamp(blendTime_, 0.0f, duration);
            blendRate_ = ApplyEasing(blendEasing_, 0.0f, 1.0f, time, duration);
        }
    }

    SyncOutput();
}

void CameraManager::SyncOutput()
{
    // 切り替え中は両カメラで補間
    if (blending_ && blendedCamera_ && pBlendFromCamera_ && pBlendToCamera_)
    {
        blendedCamera_->BlendFrom(*pBlendFromCamera_, *pBlendToCamera_, blendRate_);
    }
    RefreshOutput();
}

void CameraManager::SyncAttachTargets()
{
    AttachmentManager *attachment = AttachmentManager::GetInstance();
    attachment->UnregisterKind(AttachKind::Camera);
    for (auto &[name, camera] : cameras_)
    {
        if (!camera->GetShouldSave())
        {
            continue;
        }
        AttachTarget target;
        target.kind = AttachKind::Camera;
        target.name = AttachName(name);
        target.camera = camera.get();
        attachment->Register(target);
    }
}

void CameraManager::RefreshOutput()
{
    if (!outputCamera_)
    {
        return;
    }
    // 描画に使う状態（アクティブか補間結果）を出力用カメラへ反映
    const Camera *pSource = (blending_ && blendedCamera_) ? blendedCamera_.get() : pActiveCamera_;
    if (!pSource)
    {
        return;
    }
    // 行列は CopyStateFrom 内で作り直し
    outputCamera_->CopyStateFrom(*pSource);
}

const ViewProjection *CameraManager::GetActiveViewProjection() const
{
    if (outputCamera_)
    {
        return &outputCamera_->GetViewProjection();
    }
    return nullptr;
}

void CameraManager::AssignActive(Camera *pCamera)
{
    pActiveCamera_ = pCamera;
    if (pCamera && pCamera->GetShouldSave())
    {
        savedActiveName_ = pCamera->GetName();
    }
}

nlohmann::json CameraManager::ToJson() const
{
    nlohmann::json list = nlohmann::json::array();
    bool hasActive = false;
    for (const std::string &name : GetCameraNames())
    {
        const Camera *pCamera = cameras_.at(name).get();
        if (!pCamera->GetShouldSave())
        {
            continue;
        }
        nlohmann::json entry = pCamera->ToJson();
        entry["name"] = name;
        list.push_back(std::move(entry));
        hasActive |= (name == savedActiveName_);
    }

    nlohmann::json state = nlohmann::json::object();
    state["active"] = hasActive ? savedActiveName_ : std::string();
    state["list"] = std::move(list);
    return state;
}

void CameraManager::FromJson(const nlohmann::json &state)
{
    if (!state.is_object())
    {
        return;
    }

    if (const auto list = state.find("list"); list != state.end() && list->is_array())
    {
        for (const nlohmann::json &entry : *list)
        {
            const std::string name = entry.value("name", std::string());
            if (name.empty())
            {
                continue;
            }
            Create(name)->FromJson(entry);
        }
    }

    // 保存しないカメラ（デバッグカメラ）の使用中は切り替えない
    Camera *pActive = Find(state.value("active", std::string()));
    if (pActive && (!pActiveCamera_ || pActiveCamera_->GetShouldSave()))
    {
        SetActive(pActive);
    }
}

std::vector<std::string> CameraManager::GetCameraNames() const
{
    std::vector<std::string> names;
    names.reserve(cameras_.size());
    for (const auto &[name, camera] : cameras_)
    {
        names.push_back(name);
    }
    std::sort(names.begin(), names.end());
    return names;
}

void CameraManager::DrawImGui()
{
#ifdef USE_IMGUI
    // 新規追加
    static std::string newCameraName;
    ImGui::SetNextItemWidth(-90.0f);
    ImGui::InputTextWithHint("##cameranewname", "新しいカメラの名前", &newCameraName);
    ImGui::SameLine();
    ImGui::BeginDisabled(newCameraName.empty());
    if (PrimaryButton(ICON_FA_PLUS " 追加##cameraadd"))
    {
        Camera *pCreated = Create(newCameraName);
        selectedName_ = pCreated->GetName();
        newCameraName.clear();
    }
    ImGui::EndDisabled();
    ImGui::Separator();

    if (cameras_.empty())
    {
        ImGui::TextColored(DebugTheme::kTextDim,
                           "カメラ未登録（上の入力欄か CameraManager::Create で追加できます）");
        return;
    }

    // 一覧（アクティブなカメラに印）
    std::vector<std::string> names = GetCameraNames();
    std::sort(names.begin(), names.end());
    std::string pendingRemove;
    ImGui::BeginChild("##cameralist", ImVec2(-1.0f, 5.5f * ImGui::GetTextLineHeightWithSpacing()), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeY);
    for (const std::string &name : names)
    {
        const bool isActive = (pActiveCamera_ && pActiveCamera_->GetName() == name);
        ImGui::PushID(name.c_str());
        // 使用中は黄色の●、それ以外はカメラのアイコン
        ImGui::TextColored(isActive ? DebugTheme::kAccentYellow : DebugTheme::kTextDim, isActive ? ICON_FA_CIRCLE : ICON_FA_VIDEO);
        ImGui::SetItemTooltip(isActive ? "いま画面に映っているカメラ" : "使っていないカメラ");
        ImGui::SameLine();
        if (ImGui::Selectable(name.c_str(), selectedName_ == name, ImGuiSelectableFlags_AllowDoubleClick))
        {
            selectedName_ = name;
            if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
            {
                SetActive(name); // ダブルクリックで切り替え
            }
        }
        ImGui::SetItemTooltip("クリックで選択 / ダブルクリックでこのカメラに切り替え / 右クリックでメニュー");
        if (ImGui::BeginPopupContextItem("##cameraRowMenu"))
        {
            selectedName_ = name;
            if (ImGui::MenuItem(ICON_FA_EXCHANGE_ALT " このカメラに切り替え", nullptr, false, !isActive))
                SetActive(name);
            if (ImGui::MenuItem(ICON_FA_SIGN_IN_ALT " 寄せて切り替え（1秒）", nullptr, false, !isActive))
                BlendTo(name, 1.0f);
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_FA_SAVE " 保存"))
            {
                ConfirmDialog::AskSave("カメラ「" + name + "」", [this, name] {
                    if (Camera *camera = Find(name))
                        camera->Save();
                });
            }
            ImGui::SetItemTooltip("シーンファイルへ保存");
            if (ImGui::MenuItem(ICON_FA_UPLOAD " 読み込み"))
            {
                ConfirmDialog::AskRevert("保存したカメラ「" + name + "」を読み込みますか？", "読み込み", [this, name] {
                    if (Camera *camera = Find(name))
                        camera->Load();
                });
            }
            ImGui::Separator();
            if (ImGui::MenuItem(ICON_FA_TRASH " 削除"))
                pendingRemove = name;
            ImGui::EndPopup();
        }
        ImGui::PopID();
    }
    ImGui::EndChild();
    if (!pendingRemove.empty())
    {
        Remove(pendingRemove);
        return; // 破棄済み
    }

    Camera *pSelected = Find(selectedName_);
    if (!pSelected)
    {
        return;
    }

    const bool selectedIsActive = (pSelected == pActiveCamera_);
    ImGui::BeginDisabled(selectedIsActive);
    if (PrimaryButton(ICON_FA_EXCHANGE_ALT " 切り替え##camerasetactive"))
    {
        SetActive(pSelected);
    }
    ImGui::SetItemTooltip("このカメラですぐ映す");
    ImGui::SameLine();
    static float blendDuration = 1.0f;
    if (NeutralButton(ICON_FA_SIGN_IN_ALT " 寄せて切り替え##camerablend"))
    {
        BlendTo(pSelected, blendDuration);
    }
    ImGui::SetItemTooltip("今のカメラから、指定の秒数をかけて寄せる");
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(70.0f);
    ImGui::DragFloat("秒##camerablendtime", &blendDuration, 0.05f, 0.0f, 10.0f, "%.2f");

    if (blending_)
    {
        ImGui::TextColored(DebugTheme::kAccentYellow, ICON_FA_SPINNER " 切り替え中 %.2f / %.2f 秒", blendTime_, blendDuration_);
    }

    ImGui::Separator();
    pSelected->DrawImGui();
#endif // USE_IMGUI
}
} // namespace Hagine
