#include "RenderTextureManager.h"
#ifdef USE_IMGUI
#include <algorithm>
#include <camera/CameraManager.h>
#include <format>
#include <object/base/BaseObjectManager.h>
#include <utility/scene/SceneSerializer.h>
#include <icon/IconsFontAwesome5.h>
#include <imgui.h>
#include <imgui_stdlib.h>
#include <utility/debug/imgui/widget/AssetDragDrop.h>
#include <utility/debug/imgui/widget/ConfirmDialog.h>
#include <utility/debug/imgui/widget/DebugUIHelper.h>
#include <utility/debug/imgui/widget/ImGuiNotification.h>

namespace Hagine {

namespace {
const char *const kBlendModeNames[] = {"なし", "通常", "加算", "減算", "乗算", "スクリーン"};

/// <summary>
/// スプライトの描画テクスチャ上の範囲（回転は見ない）
/// </summary>
void SpriteRect(const RenderTextureSprite &sprite, Vector2 &outMin, Vector2 &outMax)
{
    outMin = {sprite.position.x - sprite.anchor.x * sprite.size.x, sprite.position.y - sprite.anchor.y * sprite.size.y};
    outMax = {outMin.x + sprite.size.x, outMin.y + sprite.size.y};
}
} // namespace

void RenderTextureManager::DrawEditor()
{
    // 選んでいた物が消えていたら選び直す
    if (!selected_.empty() && !Find(selected_))
    {
        selected_.clear();
    }
    if (selected_.empty() && !targets_.empty())
    {
        selected_ = targets_.front()->GetName();
    }

    ImGui::BeginChild("##rtList", ImVec2(180.0f, 0.0f), ImGuiChildFlags_Borders | ImGuiChildFlags_ResizeX);
    DrawList();
    ImGui::EndChild();

    ImGui::SameLine();
    ImGui::BeginChild("##rtDetails", ImVec2(0.0f, 0.0f));
    if (RenderTexture *pTarget = Find(selected_))
    {
        DrawDetails(*pTarget);
    }
    ImGui::EndChild();
}

void RenderTextureManager::DrawList()
{
    if (PrimaryButton(ICON_FA_PLUS " 追加", ImVec2(-1.0f, 0.0f)))
    {
        ImGui::OpenPopup("##rtCreate");
    }
    if (ImGui::BeginPopup("##rtCreate"))
    {
        ImGui::SetNextItemWidth(200.0f);
        ImGui::InputText("名前", &newName_);
        ImGui::SetNextItemWidth(200.0f);
        ImGui::InputInt2("大きさ", newSize_);
        const bool duplicated = Find(newName_) != nullptr;
        ImGui::BeginDisabled(newName_.empty() || duplicated);
        if (ConfirmButton("作成"))
        {
            RenderTexture *pTarget = Create(newName_, static_cast<uint32_t>((std::max)(newSize_[0], 1)),
                                            static_cast<uint32_t>((std::max)(newSize_[1], 1)));
            if (pTarget)
            {
                selected_ = pTarget->GetName();
                selectedSprite_.clear();
                renameBuffer_.clear();
                editSize_[0] = 0;
                clearColorEditing_ = false;
            }
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndDisabled();
        if (duplicated)
        {
            ImGui::SameLine();
            ImGui::TextDisabled("同じ名前があります");
        }
        ImGui::EndPopup();
    }
    if (NeutralButton("保存##rtSave", ImVec2(-1.0f, 0.0f)))
    {
        ConfirmDialog::AskSave("描画テクスチャ", [] {
            SceneSerializer::GetInstance()->SaveRenderTextures(SceneSerializer::CurrentSceneName());
        });
    }
    ImGui::SetItemTooltip("今のシーンファイルに書く（Ctrl+S でも入る）");

    ImGui::Separator();
    for (const auto &target : targets_)
    {
        const RenderTextureSettings &settings = target->GetSettings();
        const std::string label = std::format("{}##rt_{}", target->GetName(), target->GetName());
        if (ImGui::Selectable(label.c_str(), target->GetName() == selected_))
        {
            selected_ = target->GetName();
            selectedSprite_.clear();
            renameBuffer_.clear();
            editSize_[0] = 0;
            clearColorEditing_ = false;
        }
        ImGui::SameLine(ImGui::GetContentRegionAvail().x - 70.0f);
        ImGui::TextDisabled("%ux%u", settings.width, settings.height);
    }
}

void RenderTextureManager::DrawDetails(RenderTexture &target)
{
    ImGui::PushID(target.GetName().c_str());
    RenderTextureSettings &settings = target.GetSettings();

    DrawPreview(target);

    // ---- 設定 ----
    ImGui::SeparatorText("設定");
    if (renameBuffer_.empty())
    {
        renameBuffer_ = target.GetName();
    }
    ImGui::SetNextItemWidth(200.0f);
    ImGui::InputText("名前", &renameBuffer_);
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
        const std::string from = target.GetName();
        if (Rename(from, renameBuffer_))
        {
            selected_ = renameBuffer_;
        }
        renameBuffer_.clear();
        ImGui::PopID();
        return;
    }

    const std::string texturePath = target.GetTexturePath();
    ImGui::TextDisabled("%s", texturePath.c_str());
    ImGui::SameLine();
    if (ImGui::SmallButton(ICON_FA_COPY "##copyPath"))
    {
        ImGui::SetClipboardText(texturePath.c_str());
    }
    ImGui::SetItemTooltip("テクスチャ名をコピー");

    const bool screenSized = settings.followScreen && settings.fitObject.empty();
    if (editSize_[0] == 0 || screenSized)
    {
        editSize_[0] = static_cast<int>(settings.width);
        editSize_[1] = static_cast<int>(settings.height);
    }
    ImGui::BeginDisabled(screenSized);
    ImGui::SetNextItemWidth(200.0f);
    ImGui::InputInt2("大きさ", editSize_);
    ImGui::SameLine();
    const bool sizeChanged = editSize_[0] != static_cast<int>(settings.width) || editSize_[1] != static_cast<int>(settings.height);
    ImGui::BeginDisabled(!sizeChanged);
    if (NeutralButton("適用##size"))
    {
        target.Resize(static_cast<uint32_t>((std::max)(editSize_[0], 1)), static_cast<uint32_t>((std::max)(editSize_[1], 1)));
        editSize_[0] = 0;
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();

    // 背景色はマウスを離したときに反映（描画先を作り直す）
    if (!clearColorEditing_)
    {
        editClearColor_ = settings.clearColor;
    }
    ImGui::SetNextItemWidth(200.0f);
    if (ImGui::ColorEdit4("背景色", &editClearColor_.x, ImGuiColorEditFlags_AlphaBar))
    {
        clearColorEditing_ = true;
    }
    if (clearColorEditing_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left))
    {
        target.SetClearColor(editClearColor_);
        clearColorEditing_ = false;
    }
    ImGui::Checkbox("毎フレーム描く", &settings.active);
    ImGui::SameLine();
    ImGui::Checkbox("トーンマップ", &settings.toneMap);

    // ---- カメラ ----
    ImGui::SeparatorText("カメラ");
    CameraManager *pCameraManager = CameraManager::GetInstance();
    const bool missing = !settings.cameraName.empty() && !pCameraManager->Find(settings.cameraName);
    std::string preview = settings.cameraName.empty() ? std::string("(なし)") : settings.cameraName + (missing ? " (見つかりません)" : "");
    if (settings.followScreen)
    {
        preview = "(メイン画面)";
    }
    ImGui::SetNextItemWidth(200.0f);
    if (ImGui::BeginCombo("##rtCamera", preview.c_str()))
    {
        if (ImGui::Selectable("(なし)", !settings.followScreen && settings.cameraName.empty()))
        {
            settings.followScreen = false;
            settings.cameraName.clear();
        }
        if (ImGui::Selectable("(メイン画面)", settings.followScreen))
        {
            settings.followScreen = true;
            settings.cameraName.clear();
        }
        ImGui::SetItemTooltip("メイン画面と同じ視点");
        for (const std::string &name : pCameraManager->GetCameraNames())
        {
            if (ImGui::Selectable(name.c_str(), !settings.followScreen && name == settings.cameraName))
            {
                settings.followScreen = false;
                settings.cameraName = name;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::BeginDisabled(!settings.followScreen && settings.cameraName.empty());
    ImGui::SameLine();
    ImGui::Checkbox("空", &settings.drawSky);
    ImGui::SameLine();
    ImGui::Checkbox("物", &settings.drawObjects);
    ImGui::SameLine();
    ImGui::Checkbox("粒", &settings.drawParticles);
    ImGui::SameLine();
    ImGui::Checkbox("貼り先を除く", &settings.hideUsers);
    ImGui::SetItemTooltip("この描画テクスチャを貼った物を映さない");
    ImGui::EndDisabled();

    // メイン画面の視点で合わせる板
    if (settings.followScreen)
    {
        BaseObjectManager *pObjectManager = BaseObjectManager::GetInstance();
        const bool boardMissing = !settings.fitObject.empty() && !pObjectManager->GetObjectByName(settings.fitObject);
        const std::string boardPreview =
            settings.fitObject.empty() ? std::string("(画面全体)") : settings.fitObject + (boardMissing ? " (見つかりません)" : "");
        ImGui::SetNextItemWidth(200.0f);
        if (ImGui::BeginCombo("板", boardPreview.c_str()))
        {
            if (ImGui::Selectable("(画面全体)", settings.fitObject.empty()))
            {
                settings.fitObject.clear();
            }
            std::vector<std::string> objectNames = pObjectManager->GetObjectNames();
            std::sort(objectNames.begin(), objectNames.end());
            for (const std::string &name : objectNames)
            {
                if (ImGui::Selectable(name.c_str(), name == settings.fitObject))
                {
                    settings.fitObject = name;
                }
            }
            ImGui::EndCombo();
        }
        ImGui::SetItemTooltip("この板の UV に合わせて映す");
    }

    // ---- スプライト ----
    ImGui::SeparatorText("スプライト");
    DrawSprites(target);

    // ---- ポストエフェクト ----
    ImGui::SeparatorText("ポストエフェクト");
    if (OffScreen *pOffScreen = target.GetOffScreen())
    {
        ImGui::PushID("effects");
        pOffScreen->DrawEffectList();
        ImGui::PopID();
    }

    ImGui::Spacing();
    ImGui::Separator();
    if (DangerButton(ICON_FA_TRASH_ALT " 削除"))
    {
        const std::string name = target.GetName();
        ImGui::PopID();
        Remove(name);
        selected_.clear();
        selectedSprite_.clear();
        ImGuiNotification::Post("描画テクスチャを削除しました: " + name, {0.82f, 0.58f, 0.36f, 1.0f});
        return;
    }
    ImGui::PopID();
}

void RenderTextureManager::DrawPreview(RenderTexture &target)
{
    const RenderTextureSettings &settings = target.GetSettings();
    const float availableWidth = ImGui::GetContentRegionAvail().x;
    const float aspect = static_cast<float>(settings.height) / static_cast<float>(settings.width);
    float width = (std::min)(availableWidth, 480.0f);
    float height = width * aspect;
    if (height > 360.0f)
    {
        height = 360.0f;
        width = height / aspect;
    }

    const ImVec2 imageMin = ImGui::GetCursorScreenPos();
    if (target.HasRendered())
    {
        ImGui::Image(static_cast<ImTextureID>(target.GetResultHandle().ptr), ImVec2(width, height));
    }
    else
    {
        ImGui::Dummy(ImVec2(width, height));
    }
    const ImVec2 imageMax(imageMin.x + width, imageMin.y + height);
    ImDrawList *pDraw = ImGui::GetWindowDrawList();
    pDraw->AddRect(imageMin, imageMax, IM_COL32(90, 90, 100, 255));

    // プレビュー上の点 → 描画テクスチャのピクセル座標
    const float scale = static_cast<float>(settings.width) / width;
    auto toTarget = [&](const ImVec2 &p) {
        return Vector2{(p.x - imageMin.x) * scale, (p.y - imageMin.y) * scale};
    };
    auto toScreen = [&](const Vector2 &p) {
        return ImVec2(imageMin.x + p.x / scale, imageMin.y + p.y / scale);
    };

    // クリックでスプライトを選んでドラッグで動かす
    auto &sprites = target.GetSprites();
    if (ImGui::IsItemHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Left))
    {
        const Vector2 point = toTarget(ImGui::GetMousePos());
        draggingSprite_ = false;
        for (auto it = sprites.rbegin(); it != sprites.rend(); ++it)
        {
            Vector2 rectMin, rectMax;
            SpriteRect(**it, rectMin, rectMax);
            if ((*it)->visible && point.x >= rectMin.x && point.x <= rectMax.x && point.y >= rectMin.y && point.y <= rectMax.y)
            {
                selectedSprite_ = (*it)->name;
                draggingSprite_ = true;
                break;
            }
        }
    }
    if (draggingSprite_)
    {
        if (!ImGui::IsMouseDown(ImGuiMouseButton_Left))
        {
            draggingSprite_ = false;
        }
        else if (RenderTextureSprite *pSprite = target.FindSprite(selectedSprite_))
        {
            const ImVec2 delta = ImGui::GetIO().MouseDelta;
            pSprite->position.x += delta.x * scale;
            pSprite->position.y += delta.y * scale;
        }
    }

    // 選んでいるスプライトの枠
    if (RenderTextureSprite *pSprite = target.FindSprite(selectedSprite_))
    {
        Vector2 rectMin, rectMax;
        SpriteRect(*pSprite, rectMin, rectMax);
        pDraw->PushClipRect(imageMin, imageMax, true);
        pDraw->AddRect(toScreen(rectMin), toScreen(rectMax), IM_COL32(255, 200, 80, 255), 0.0f, 0, 1.5f);
        pDraw->PopClipRect();
    }
}

void RenderTextureManager::DrawSprites(RenderTexture &target)
{
    auto &sprites = target.GetSprites();

    // 追加（画像のドロップでも足せる）
    if (NeutralButton(ICON_FA_PLUS "##addSprite"))
    {
        RenderTextureSprite *pSprite = target.AddSprite("Sprite", "debug/white1x1.png");
        pSprite->size = {100.0f, 100.0f};
        selectedSprite_ = pSprite->name;
    }
    ImGui::SetItemTooltip("画像をドロップしても追加できます");
    std::string dropped;
    if (AssetDragDrop::TextureTarget(dropped))
    {
        const size_t slash = dropped.find_last_of('/');
        const size_t dot = dropped.find_last_of('.');
        const size_t begin = (slash == std::string::npos) ? 0 : slash + 1;
        const std::string stem = dropped.substr(begin, (dot == std::string::npos || dot < begin) ? std::string::npos : dot - begin);
        selectedSprite_ = target.AddSprite(stem, dropped)->name;
    }

    // 一覧（上が奥）
    int moveFrom = -1;
    int moveTo = -1;
    std::string removeName;
    for (int i = 0; i < static_cast<int>(sprites.size()); ++i)
    {
        RenderTextureSprite &sprite = *sprites[i];
        ImGui::PushID(i);
        ImGui::Checkbox("##visible", &sprite.visible);
        ImGui::SameLine();
        if (ImGui::Selectable(sprite.name.c_str(), sprite.name == selectedSprite_, ImGuiSelectableFlags_AllowOverlap,
                              ImVec2(ImGui::GetContentRegionAvail().x - ImGui::GetFrameHeight() * 2.0f - 8.0f, 0.0f)))
        {
            selectedSprite_ = sprite.name;
        }
        ImGui::SameLine();
        if (ImGui::ArrowButton("##up", ImGuiDir_Up) && i > 0)
        {
            moveFrom = i;
            moveTo = i - 1;
        }
        ImGui::SameLine();
        if (ImGui::ArrowButton("##down", ImGuiDir_Down) && i + 1 < static_cast<int>(sprites.size()))
        {
            moveFrom = i;
            moveTo = i + 1;
        }
        ImGui::PopID();
    }
    if (moveFrom >= 0)
    {
        target.MoveSprite(moveFrom, moveTo);
    }

    // 選んでいるスプライトの中身
    RenderTextureSprite *pSprite = target.FindSprite(selectedSprite_);
    if (!pSprite)
    {
        return;
    }
    ImGui::Spacing();
    ImGui::PushID("spriteDetail");
    ImGui::PushItemWidth(220.0f);

    std::string texture = pSprite->texturePath;
    ImGui::InputText("画像", &texture);
    if (ImGui::IsItemDeactivatedAfterEdit())
    {
        target.SetSpriteTexture(*pSprite, texture);
    }
    if (AssetDragDrop::TextureTarget(dropped))
    {
        target.SetSpriteTexture(*pSprite, dropped);
    }
    ImGui::DragFloat2("位置", &pSprite->position.x, 1.0f);
    ImGui::DragFloat2("大きさ", &pSprite->size.x, 1.0f, 0.0f, 8192.0f);
    ImGui::SameLine();
    if (ImGui::SmallButton("原寸"))
    {
        pSprite->sprite->ResetSizeToTexture();
        pSprite->size = pSprite->sprite->GetSize();
    }
    ImGui::SliderAngle("回転", &pSprite->rotation, -180.0f, 180.0f);
    ImGui::DragFloat2("基準点", &pSprite->anchor.x, 0.01f, 0.0f, 1.0f);
    ImGui::ColorEdit4("色", &pSprite->color.x, ImGuiColorEditFlags_AlphaBar);
    int blend = static_cast<int>(pSprite->blendMode);
    if (ImGui::Combo("合成", &blend, kBlendModeNames, IM_ARRAYSIZE(kBlendModeNames)))
    {
        pSprite->blendMode = static_cast<BlendMode>(blend);
    }
    ImGui::PopItemWidth();
    if (DangerButton(ICON_FA_TRASH_ALT " 外す"))
    {
        removeName = pSprite->name;
    }
    ImGui::PopID();

    if (!removeName.empty())
    {
        target.RemoveSprite(removeName);
        selectedSprite_.clear();
    }
}

} // namespace Hagine
#endif // USE_IMGUI
