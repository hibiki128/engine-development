#ifdef USE_IMGUI
#include "MaterialGraphEditor.h"
#include <algorithm>
#include <cfloat>
#include <format>
#include <asset/AssetPath.h>
#include <graphics/texture/TextureManager.h>
#include <icon/IconsFontAwesome5.h>
#include <imgui_stdlib.h>
#include <object/base/BaseObject.h>
#include <render/target/RenderTextureManager.h>
#include <utility/debug/imgui/widget/AssetDragDrop.h>
#include <utility/debug/imgui/widget/ConfirmDialog.h>
#include <utility/debug/imgui/widget/DebugUIHelper.h>
#include <utility/debug/imgui/widget/ImGuiNotification.h>
#include <utility/debug/imgui/gizmo/ImGuizmoManager.h>

namespace ed = ax::NodeEditor;

namespace Hagine {

namespace {
const char *const kCreatePopup = "##mgCreate";
const char *const kNewPopup = "##mgNew";

constexpr ImVec4 kNodeBackground = {0.13f, 0.14f, 0.16f, 1.0f};
constexpr ImVec4 kPinColor = {0.80f, 0.82f, 0.88f, 0.90f};
constexpr ImVec4 kLinkColor = {0.70f, 0.72f, 0.78f, 0.85f};
constexpr ImVec4 kLinkAccept = {0.45f, 0.85f, 0.55f, 1.0f};
constexpr ImVec4 kLinkReject = {0.90f, 0.35f, 0.35f, 1.0f};

// 分類の並びと色
struct Category
{
    const char *name;
    ImVec4 color;
};
constexpr Category kCategories[] = {
    {"入力", {0.56f, 0.70f, 0.88f, 1.0f}},
    {"値", {0.95f, 0.80f, 0.40f, 1.0f}},
    {"テクスチャ", {0.62f, 0.83f, 0.66f, 1.0f}},
    {"計算", {0.80f, 0.72f, 0.92f, 1.0f}},
    {"ベクトル", {0.70f, 0.78f, 0.95f, 1.0f}},
    {"UV", {0.55f, 0.85f, 0.85f, 1.0f}},
    {"効果", {0.95f, 0.62f, 0.50f, 1.0f}},
    {"出力", {0.95f, 0.72f, 0.35f, 1.0f}},
};

ImVec4 CategoryColor(const char *category)
{
    for (const Category &c : kCategories)
    {
        if (std::string(c.name) == category)
        {
            return c.color;
        }
    }
    return {0.72f, 0.72f, 0.74f, 1.0f};
}

/// <summary>
/// 選んでいる画像を文字に（RenderTexture/ は短く）
/// </summary>
std::string TextureLabel(const std::string &path)
{
    return path.empty() ? std::string("(なし)") : path;
}
} // namespace

MaterialGraphEditor *MaterialGraphEditor::GetInstance()
{
    static MaterialGraphEditor instance;
    return &instance;
}

MaterialGraphEditor::MaterialGraphEditor()
{
    ed::Config config;
    config.SettingsFile = nullptr;
    pContext_ = ed::CreateEditor(&config);
}

MaterialGraphEditor::~MaterialGraphEditor()
{
    if (pContext_)
    {
        ed::DestroyEditor(pContext_);
    }
}

bool MaterialGraphEditor::DecodePin(int pinId, int &outNode, int &outPin, bool &outOutput)
{
    if (pinId < 1000000 || pinId >= 500000000)
    {
        return false;
    }
    const int local = pinId - 1000000;
    outNode = local / 32;
    outPin = (local % 32) / 2;
    outOutput = (local % 2) == 1;
    return true;
}

void MaterialGraphEditor::Open(const std::string &name)
{
    if (!MaterialGraphManager::GetInstance()->Get(name))
    {
        ImGuiNotification::Post("マテリアルグラフが見つかりません: " + name, {0.85f, 0.42f, 0.42f, 1.0f});
        return;
    }
    current_ = name;
    positionsPending_ = true;
    navigateCountdown_ = 3;
    selectedNode_ = -1;
}

void MaterialGraphEditor::OnStructureChanged(MaterialGraphManager::Entry &entry)
{
    entry.modified = true;
    MaterialGraphManager::GetInstance()->Compile(entry);
}

// -------------------------------------------------------
// 窓
// -------------------------------------------------------

void MaterialGraphEditor::Draw()
{
    MaterialGraphManager::Entry *pEntry = current_.empty() ? nullptr : MaterialGraphManager::GetInstance()->Get(current_);
    DrawToolbar(pEntry);
    if (!pEntry)
    {
        return;
    }

    ed::SetCurrentEditor(pContext_);
    if (positionsPending_)
    {
        for (const MaterialNode &node : pEntry->graph.GetNodes())
        {
            ed::SetNodePosition(ed::NodeId(node.id), ImVec2(node.x, node.y));
        }
        positionsPending_ = false;
    }

    const float available = ImGui::GetContentRegionAvail().x;
    const float inspectorWidth = (std::min)(inspectorWidth_, available * 0.45f);
    const float canvasWidth = (std::max)(200.0f, available - inspectorWidth - 8.0f);
    DrawCanvas(*pEntry, canvasWidth);

    ImGui::SameLine();
    ImGui::BeginChild("##mgInspector", ImVec2(inspectorWidth, 0.0f), ImGuiChildFlags_Borders);
    DrawInspector(*pEntry);
    ImGui::EndChild();

    // ドラッグで動かした位置をデータへ写す
    for (MaterialNode &node : pEntry->graph.GetNodes())
    {
        const ImVec2 position = ed::GetNodePosition(ed::NodeId(node.id));
        if (position.x != FLT_MAX && position.y != FLT_MAX && (position.x != node.x || position.y != node.y))
        {
            node.x = position.x;
            node.y = position.y;
            pEntry->modified = true;
        }
    }
    ed::SetCurrentEditor(nullptr);
}

void MaterialGraphEditor::DrawToolbar(MaterialGraphManager::Entry *pEntry)
{
    MaterialGraphManager *pManager = MaterialGraphManager::GetInstance();

    ImGui::SetNextItemWidth(220.0f);
    const std::string preview = current_.empty() ? std::string("(開く)") : current_ + (pEntry && pEntry->modified ? " *" : "");
    if (ImGui::BeginCombo("##mgFile", preview.c_str()))
    {
        for (const std::string &name : pManager->ListFiles())
        {
            if (ImGui::Selectable(name.c_str(), name == current_))
            {
                Open(name);
            }
        }
        ImGui::EndCombo();
    }
    ImGui::SameLine();
    if (NeutralButton(ICON_FA_PLUS " 新規"))
    {
        ImGui::OpenPopup(kNewPopup);
    }
    if (ImGui::BeginPopup(kNewPopup))
    {
        ImGui::SetNextItemWidth(200.0f);
        ImGui::InputText("名前", &newName_);
        if (ConfirmButton("作成"))
        {
            if (pManager->CreateNew(newName_))
            {
                Open(newName_);
                ImGui::CloseCurrentPopup();
            }
            else
            {
                ImGuiNotification::Post("同じ名前があります: " + newName_, {0.85f, 0.42f, 0.42f, 1.0f});
            }
        }
        ImGui::EndPopup();
    }
    if (!pEntry)
    {
        return;
    }

    ImGui::SameLine();
    ImGui::BeginDisabled(!pEntry->modified);
    if (PrimaryButton(ICON_FA_SAVE " 保存"))
    {
        const std::string graphName = current_;
        ConfirmDialog::AskSave("マテリアルグラフ「" + graphName + "」", [graphName] {
            if (MaterialGraphManager::GetInstance()->Save(graphName))
            {
                ImGuiNotification::Post("マテリアルグラフを保存しました: " + graphName, {0.45f, 0.68f, 0.52f, 1.0f});
            }
        });
    }
    ImGui::EndDisabled();

    ImGui::SameLine();
    if (NeutralButton("選択に割り当て"))
    {
        int count = 0;
        for (BaseObject *pObject : ImGuizmoManager::GetInstance()->GetSelectedTargets())
        {
            if (pObject)
            {
                pObject->SetMaterialGraph(current_);
                ++count;
            }
        }
        ImGuiNotification::Post(std::format("{} 個に割り当てました", count), {0.45f, 0.68f, 0.52f, 1.0f});
    }

    ImGui::SameLine();
    ImGui::Checkbox("HLSL", &showSource_);

    ImGui::SameLine();
    if (pEntry->error.empty())
    {
        ImGui::TextColored(DebugTheme::kAccentGreen, ICON_FA_CHECK);
    }
    else
    {
        ImGui::TextColored(DebugTheme::kAccentOrange, ICON_FA_EXCLAMATION_TRIANGLE " エラー");
        ImGui::SetItemTooltip("%s", pEntry->error.c_str());
    }
}

// -------------------------------------------------------
// キャンバス
// -------------------------------------------------------

void MaterialGraphEditor::DrawCanvas(MaterialGraphManager::Entry &entry, float width)
{
    ed::Begin("MaterialGraph", ImVec2(width, 0.0f));

    for (MaterialNode &node : entry.graph.GetNodes())
    {
        DrawNode(entry, node);
    }

    ed::PushStyleColor(ed::StyleColor_Flow, kLinkAccept);
    for (const MaterialLink &link : entry.graph.GetLinks())
    {
        ed::Link(ed::LinkId(LinkId(link.id)), ed::PinId(PinId(link.fromNode, link.fromPin, true)),
                 ed::PinId(PinId(link.toNode, link.toPin, false)), kLinkColor, 2.0f);
    }
    ed::PopStyleColor();

    HandleCreate(entry);
    HandleDelete(entry);
    DrawCreateMenu(entry);

    // 選んだノードをインスペクタへ
    if (ed::GetSelectedObjectCount() > 0)
    {
        ed::NodeId nodes[1];
        if (ed::GetSelectedNodes(nodes, 1) > 0)
        {
            selectedNode_ = static_cast<int>(nodes[0].Get());
        }
    }

    if (navigateCountdown_ > 0 && --navigateCountdown_ == 0)
    {
        ed::NavigateToContent(0.0f);
    }
    ed::End();
}

void MaterialGraphEditor::DrawNode(MaterialGraphManager::Entry &entry, MaterialNode &node)
{
    const MaterialNodeDesc &desc = MaterialGraph::Desc(node.type);
    const ImVec4 accent = CategoryColor(desc.category);

    ed::PushStyleColor(ed::StyleColor_NodeBg, kNodeBackground);
    ed::PushStyleColor(ed::StyleColor_NodeBorder, ImVec4(accent.x, accent.y, accent.z, 0.6f));
    ed::PushStyleVar(ed::StyleVar_NodeRounding, 6.0f);
    ed::BeginNode(ed::NodeId(node.id));
    ImGui::PushID(node.id);

    // 見出し
    if (node.type == MaterialNodeType::Param || node.type == MaterialNodeType::ColorParam)
    {
        ImGui::TextColored(accent, "%s  %s", desc.label, node.name.c_str());
    }
    else
    {
        ImGui::TextColored(accent, "%s", desc.label);
    }

    // ノード自体の値
    switch (node.type)
    {
    case MaterialNodeType::Float:
    case MaterialNodeType::Param:
        ImGui::SetNextItemWidth(90.0f);
        if (ImGui::DragFloat("##value", &node.value.x, 0.01f))
        {
            node.value = {node.value.x, node.value.x, node.value.x, node.value.x};
            entry.modified = true;
        }
        break;
    case MaterialNodeType::Color:
    case MaterialNodeType::ColorParam:
    case MaterialNodeType::Vector:
        ImGui::ColorButton("##swatch", ImVec4(node.value.x, node.value.y, node.value.z, node.value.w),
                           ImGuiColorEditFlags_AlphaPreview, ImVec2(90.0f, 16.0f));
        break;
    case MaterialNodeType::Texture:
    {
        const std::string path = node.texture.empty() ? std::string("debug/white1x1.png") : node.texture;
        TextureManager::GetInstance()->LoadTexture(path);
        const D3D12_GPU_DESCRIPTOR_HANDLE handle = TextureManager::GetInstance()->GetSrvHandleGPU(AssetPath::Image(path));
        ImGui::Image(static_cast<ImTextureID>(handle.ptr), ImVec2(64.0f, 64.0f));
        break;
    }
    default:
        break;
    }

    // 入力ピン（左）と出力ピン（右）
    ImGui::BeginGroup();
    for (int i = 0; i < static_cast<int>(desc.inputs.size()); ++i)
    {
        ed::BeginPin(ed::PinId(PinId(node.id, i, false)), ed::PinKind::Input);
        const bool connected = entry.graph.FindLinkTo(node.id, i) != nullptr;
        ImGui::TextColored(kPinColor, "%s %s", connected ? ICON_FA_CIRCLE : ICON_FA_DOT_CIRCLE, desc.inputs[i]);
        ed::EndPin();
    }
    ImGui::EndGroup();
    if (!desc.outputs.empty())
    {
        ImGui::SameLine(0.0f, desc.inputs.empty() ? 0.0f : 24.0f);
        ImGui::BeginGroup();
        for (int i = 0; i < static_cast<int>(desc.outputs.size()); ++i)
        {
            ed::BeginPin(ed::PinId(PinId(node.id, i, true)), ed::PinKind::Output);
            ImGui::TextColored(kPinColor, "%s %s", desc.outputs[i], ICON_FA_CIRCLE);
            ed::EndPin();
        }
        ImGui::EndGroup();
    }

    ImGui::PopID();
    ed::EndNode();
    ed::PopStyleVar();
    ed::PopStyleColor(2);
}

void MaterialGraphEditor::HandleCreate(MaterialGraphManager::Entry &entry)
{
    if (ed::BeginCreate(kLinkAccept, 2.0f))
    {
        ed::PinId startId, endId;
        if (ed::QueryNewLink(&startId, &endId))
        {
            int aNode = 0, aPin = 0, bNode = 0, bPin = 0;
            bool aOut = false, bOut = false;
            if (DecodePin(static_cast<int>(startId.Get()), aNode, aPin, aOut) &&
                DecodePin(static_cast<int>(endId.Get()), bNode, bPin, bOut))
            {
                if (aOut == bOut || aNode == bNode)
                {
                    ed::RejectNewItem(kLinkReject, 2.0f);
                }
                else if (ed::AcceptNewItem())
                {
                    const int fromNode = aOut ? aNode : bNode;
                    const int fromPin = aOut ? aPin : bPin;
                    const int toNode = aOut ? bNode : aNode;
                    const int toPin = aOut ? bPin : aPin;
                    if (entry.graph.Connect(fromNode, fromPin, toNode, toPin))
                    {
                        OnStructureChanged(entry);
                    }
                    else
                    {
                        ImGuiNotification::Post("つなげません（輪になります）", {0.85f, 0.42f, 0.42f, 1.0f});
                    }
                }
            }
        }

        // ピンから空き地へ離したら、その場にノードを足してつなぐ
        ed::PinId pinId;
        if (ed::QueryNewNode(&pinId))
        {
            int nodeId = 0, pin = 0;
            bool output = false;
            if (DecodePin(static_cast<int>(pinId.Get()), nodeId, pin, output) && ed::AcceptNewItem())
            {
                pendingNode_ = nodeId;
                pendingPin_ = pin;
                pendingOutput_ = output;
                createPosition_ = ed::ScreenToCanvas(ImGui::GetMousePos());
                openCreateMenu_ = true;
            }
        }
    }
    ed::EndCreate();
}

void MaterialGraphEditor::HandleDelete(MaterialGraphManager::Entry &entry)
{
    if (ed::BeginDelete())
    {
        bool changed = false;
        ed::LinkId linkId;
        while (ed::QueryDeletedLink(&linkId))
        {
            if (ed::AcceptDeletedItem())
            {
                entry.graph.Disconnect(static_cast<int>(linkId.Get()) - 500000000);
                changed = true;
            }
        }
        ed::NodeId nodeId;
        while (ed::QueryDeletedNode(&nodeId))
        {
            const MaterialNode *pNode = entry.graph.FindNode(static_cast<int>(nodeId.Get()));
            if (pNode && pNode->type == MaterialNodeType::Output)
            {
                ed::RejectDeletedItem();
                continue;
            }
            if (ed::AcceptDeletedItem())
            {
                entry.graph.RemoveNode(static_cast<int>(nodeId.Get()));
                if (selectedNode_ == static_cast<int>(nodeId.Get()))
                {
                    selectedNode_ = -1;
                }
                changed = true;
            }
        }
        if (changed)
        {
            OnStructureChanged(entry);
        }
    }
    ed::EndDelete();
}

void MaterialGraphEditor::DrawCreateMenu(MaterialGraphManager::Entry &entry)
{
    ed::Suspend();
    if (ed::ShowBackgroundContextMenu())
    {
        createPosition_ = ed::ScreenToCanvas(ImGui::GetMousePos());
        pendingNode_ = -1;
        openCreateMenu_ = true;
    }
    if (openCreateMenu_)
    {
        ImGui::OpenPopup(kCreatePopup);
        openCreateMenu_ = false;
    }
    if (ImGui::BeginPopup(kCreatePopup))
    {
        MaterialNodeType created = MaterialNodeType::Count;
        for (const Category &category : kCategories)
        {
            if (std::string(category.name) == "出力")
            {
                continue;
            }
            ImGui::PushStyleColor(ImGuiCol_Text, category.color);
            const bool open = ImGui::BeginMenu(category.name);
            ImGui::PopStyleColor();
            if (!open)
            {
                continue;
            }
            for (int t = 0; t < static_cast<int>(MaterialNodeType::Count); ++t)
            {
                const MaterialNodeDesc &desc = MaterialGraph::Desc(static_cast<MaterialNodeType>(t));
                if (desc.type == MaterialNodeType::Output || std::string(desc.category) != category.name)
                {
                    continue;
                }
                if (ImGui::MenuItem(desc.label))
                {
                    created = desc.type;
                }
            }
            ImGui::EndMenu();
        }

        if (created != MaterialNodeType::Count)
        {
            const int newId = entry.graph.AddNode(created, createPosition_.x, createPosition_.y)->id;
            ed::SetNodePosition(ed::NodeId(newId), createPosition_);

            // ピンから引き出したときはつなぐ
            if (pendingNode_ >= 0)
            {
                const MaterialNodeDesc &desc = MaterialGraph::Desc(created);
                if (pendingOutput_ && !desc.inputs.empty())
                {
                    entry.graph.Connect(pendingNode_, pendingPin_, newId, 0);
                }
                else if (!pendingOutput_ && !desc.outputs.empty())
                {
                    entry.graph.Connect(newId, 0, pendingNode_, pendingPin_);
                }
            }
            pendingNode_ = -1;
            selectedNode_ = newId;
            OnStructureChanged(entry);
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
    ed::Resume();
}

// -------------------------------------------------------
// 右側
// -------------------------------------------------------

void MaterialGraphEditor::DrawInspector(MaterialGraphManager::Entry &entry)
{
    MaterialGraphSettings &settings = entry.graph.GetSettings();
    ImGui::SeparatorText("設定");
    if (ImGui::Checkbox("ライト", &settings.lighting))
    {
        entry.modified = true;
    }
    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::SliderFloat("##alphaClip", &settings.alphaClip, 0.0f, 1.0f, "アルファのしきい値 %.2f"))
    {
        entry.modified = true;
    }

    if (MaterialNode *pNode = entry.graph.FindNode(selectedNode_))
    {
        DrawNodeInspector(entry, *pNode);
    }

    if (!entry.error.empty())
    {
        ImGui::SeparatorText("エラー");
        ImGui::PushStyleColor(ImGuiCol_Text, DebugTheme::kAccentOrange);
        ImGui::TextWrapped("%s", entry.error.c_str());
        ImGui::PopStyleColor();
    }

    if (showSource_)
    {
        ImGui::SeparatorText("HLSL");
        ImGui::InputTextMultiline("##source", &entry.source, ImVec2(-1.0f, 300.0f), ImGuiInputTextFlags_ReadOnly);
    }
}

void MaterialGraphEditor::DrawNodeInspector(MaterialGraphManager::Entry &entry, MaterialNode &node)
{
    const MaterialNodeDesc &desc = MaterialGraph::Desc(node.type);
    ImGui::SeparatorText(desc.label);
    ImGui::PushID(node.id);
    ImGui::PushItemWidth(-1.0f);

    switch (node.type)
    {
    case MaterialNodeType::Float:
        if (ImGui::DragFloat("##value", &node.value.x, 0.01f))
        {
            node.value = {node.value.x, node.value.x, node.value.x, node.value.x};
            entry.modified = true;
        }
        break;
    case MaterialNodeType::Vector:
        if (ImGui::DragFloat4("##value", &node.value.x, 0.01f))
        {
            entry.modified = true;
        }
        break;
    case MaterialNodeType::Color:
        if (ImGui::ColorEdit4("##value", &node.value.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR))
        {
            entry.modified = true;
        }
        break;
    case MaterialNodeType::Param:
    case MaterialNodeType::ColorParam:
    {
        ImGui::InputText("##name", &node.name);
        if (ImGui::IsItemDeactivatedAfterEdit())
        {
            // パラメータ名の一覧を作り直す
            OnStructureChanged(entry);
        }
        const bool changed = node.type == MaterialNodeType::Param
                                 ? ImGui::DragFloat("##value", &node.value.x, 0.01f)
                                 : ImGui::ColorEdit4("##value", &node.value.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR);
        if (changed)
        {
            if (node.type == MaterialNodeType::Param)
            {
                node.value = {node.value.x, node.value.x, node.value.x, node.value.x};
            }
            entry.modified = true;
        }
        break;
    }
    case MaterialNodeType::Texture:
    {
        ImGui::InputText("##texture", &node.texture);
        if (ImGui::IsItemDeactivatedAfterEdit())
        {
            entry.modified = true;
        }
        std::string dropped;
        if (AssetDragDrop::TextureTarget(dropped))
        {
            node.texture = dropped;
            entry.modified = true;
        }
        if (ImGui::Button("描画テクスチャ##rtPick", ImVec2(-1.0f, 0.0f)))
        {
            ImGui::OpenPopup("##rtPickPopup");
        }
        if (ImGui::BeginPopup("##rtPickPopup"))
        {
            const std::vector<std::string> names = RenderTextureManager::GetInstance()->GetNames();
            if (names.empty())
            {
                ImGui::TextDisabled("(なし)");
            }
            for (const std::string &name : names)
            {
                const std::string path = std::string(TextureManager::kRenderTexturePrefix) + name;
                if (ImGui::Selectable(name.c_str(), node.texture == path))
                {
                    node.texture = path;
                    entry.modified = true;
                }
            }
            ImGui::EndPopup();
        }
        ImGui::TextDisabled("%s", TextureLabel(node.texture).c_str());
        break;
    }
    default:
        break;
    }

    // つながっていない入力ピンの値
    for (int i = 0; i < static_cast<int>(desc.inputs.size()); ++i)
    {
        if (entry.graph.FindLinkTo(node.id, i))
        {
            continue;
        }
        if (i < static_cast<int>(desc.inputDefaultKinds.size()) && desc.inputDefaultKinds[i] == MaterialInputDefault::UV)
        {
            ImGui::TextDisabled("%s: メッシュのUV", desc.inputs[i]);
            continue;
        }
        ImGui::PushID(i);
        ImGui::TextUnformatted(desc.inputs[i]);
        Vector4 &value = node.inputs[i];
        const bool isColorInput = node.type == MaterialNodeType::Output && (i == 0 || i == 2);
        const bool changed = isColorInput ? ImGui::ColorEdit4("##input", &value.x, ImGuiColorEditFlags_Float | ImGuiColorEditFlags_HDR)
                                          : ImGui::DragFloat4("##input", &value.x, 0.01f);
        if (changed)
        {
            entry.modified = true;
        }
        ImGui::PopID();
    }

    ImGui::PopItemWidth();
    ImGui::PopID();
}

} // namespace Hagine
#endif // USE_IMGUI
