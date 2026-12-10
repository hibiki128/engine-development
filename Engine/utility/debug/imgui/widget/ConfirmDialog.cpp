#include "ConfirmDialog.h"
#ifdef USE_IMGUI
#include "DebugUIHelper.h"
#include <imgui.h>
#endif // USE_IMGUI

namespace Hagine {

namespace {
constexpr const char *kPopupId = "###ConfirmDialog";
constexpr float kButtonWidth = 120.0f;

/// <summary>
/// 表示中のダイアログの状態
/// </summary>
struct DialogState
{
    ConfirmDialogDesc desc;   // 内容
    bool open = false;        // 開いているか
    bool requestOpen = false; // 次の描画で開くか
    int openFrames = 0;       // 開いてからのフレーム数
};

DialogState &State()
{
    static DialogState state;
    return state;
}
} // namespace

void ConfirmDialog::Open(ConfirmDialogDesc desc)
{
    DialogState &state = State();
    state.desc = std::move(desc);
    state.open = false;
    state.requestOpen = true;
    state.openFrames = 0;
}

void ConfirmDialog::Ask(const std::string &title, const std::string &message, const std::string &okLabel,
                        std::function<void()> onOk, ConfirmDialogStyle style)
{
    ConfirmDialogDesc desc;
    desc.title = title;
    desc.message = message;
    desc.buttons.push_back({okLabel, std::move(onOk), style});
    Open(std::move(desc));
}

void ConfirmDialog::AskSave(const std::string &target, std::function<void()> onSave)
{
    Ask("保存", target + "を保存しますか？", "保存", std::move(onSave), ConfirmDialogStyle::Confirm);
}

void ConfirmDialog::AskRevert(const std::string &message, const std::string &okLabel, std::function<void()> onRevert)
{
    Ask("確認", message, okLabel, std::move(onRevert), ConfirmDialogStyle::Danger);
}

void ConfirmDialog::Close()
{
    State() = DialogState{};
}

bool ConfirmDialog::IsOpen()
{
    const DialogState &state = State();
    return state.open || state.requestOpen;
}

void ConfirmDialog::Draw()
{
#ifdef USE_IMGUI
    DialogState &state = State();
    const std::string id = state.desc.title + kPopupId;
    if (state.requestOpen)
    {
        ImGui::OpenPopup(id.c_str());
        state.requestOpen = false;
        state.open = true;
    }
    if (!state.open)
    {
        return;
    }

    // 画面の中央に出す
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, {0.5f, 0.5f});
    if (!ImGui::BeginPopupModal(id.c_str(), nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings))
    {
        state.open = false;
        return;
    }

    ImGui::TextUnformatted(state.desc.message.c_str());
    ImGui::Spacing();

    int pressed = -1;
    bool cancel = false;
    for (size_t i = 0; i < state.desc.buttons.size(); ++i)
    {
        const ConfirmDialogButton &button = state.desc.buttons[i];
        if (i > 0)
        {
            ImGui::SameLine();
        }
        const std::string label = button.label + "##confirmDialog" + std::to_string(i);
        bool hit = false;
        switch (button.style)
        {
        case ConfirmDialogStyle::Danger:
            hit = DangerButton(label.c_str(), {kButtonWidth, 0.0f});
            break;
        case ConfirmDialogStyle::Neutral:
            hit = NeutralButton(label.c_str(), {kButtonWidth, 0.0f});
            break;
        default:
            hit = ConfirmButton(label.c_str(), {kButtonWidth, 0.0f});
            break;
        }
        if (hit)
        {
            pressed = static_cast<int>(i);
        }
    }
    if (!state.desc.buttons.empty())
    {
        ImGui::SameLine();
    }
    if (NeutralButton("キャンセル##confirmDialog", {kButtonWidth, 0.0f}))
    {
        cancel = true;
    }

    // 開いたフレームのキー入力は使わない
    if (state.openFrames > 0 && ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows))
    {
        if (!state.desc.buttons.empty() &&
            (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)))
        {
            pressed = 0;
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
        {
            cancel = true;
        }
    }
    ++state.openFrames;

    if (pressed < 0 && !cancel)
    {
        ImGui::EndPopup();
        return;
    }

    // 閉じてから処理を実行（処理の中で次のダイアログを開ける）
    std::function<void()> action;
    if (pressed >= 0)
    {
        action = std::move(state.desc.buttons[static_cast<size_t>(pressed)].onPress);
    }
    ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
    state = DialogState{};
    if (action)
    {
        action();
    }
#endif // USE_IMGUI
}

} // namespace Hagine
