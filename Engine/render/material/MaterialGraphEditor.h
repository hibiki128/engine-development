#pragma once
#ifdef USE_IMGUI
#include "MaterialGraphManager.h"
#include <imgui.h>
#include <imgui_node_editor.h>
#include <string>

namespace Hagine {

/// <summary>
/// マテリアルグラフのエディタ（左がノード、右が選んだノードと設定）
/// </summary>
class MaterialGraphEditor
{
  public:
    /// <summary>
    /// インスタンスを取得
    /// </summary>
    static MaterialGraphEditor *GetInstance();

    /// <summary>
    /// 窓の中身を描く（Begin/End は呼び出し側）
    /// </summary>
    void Draw();

    /// <summary>
    /// グラフを開く
    /// </summary>
    /// <param name="name">名前</param>
    void Open(const std::string &name);

  private:
    MaterialGraphEditor();
    ~MaterialGraphEditor();
    MaterialGraphEditor(const MaterialGraphEditor &) = delete;
    MaterialGraphEditor &operator=(const MaterialGraphEditor &) = delete;

    void DrawToolbar(MaterialGraphManager::Entry *pEntry);
    void DrawCanvas(MaterialGraphManager::Entry &entry, float width);
    void DrawNode(MaterialGraphManager::Entry &entry, MaterialNode &node);
    void HandleCreate(MaterialGraphManager::Entry &entry);
    void HandleDelete(MaterialGraphManager::Entry &entry);
    void DrawCreateMenu(MaterialGraphManager::Entry &entry);
    void DrawInspector(MaterialGraphManager::Entry &entry);
    void DrawNodeInspector(MaterialGraphManager::Entry &entry, MaterialNode &node);

    /// <summary>
    /// つながりやノードを変えたあとの作り直し
    /// </summary>
    void OnStructureChanged(MaterialGraphManager::Entry &entry);

    // ---- ID（種類ごとに範囲を分ける。0 は使えない）----
    static int PinId(int nodeId, int pin, bool output) { return 1000000 + nodeId * 32 + pin * 2 + (output ? 1 : 0); }
    static int LinkId(int linkId) { return 500000000 + linkId; }
    static bool DecodePin(int pinId, int &outNode, int &outPin, bool &outOutput);

    ax::NodeEditor::EditorContext *pContext_ = nullptr;
    std::string current_;            // 開いているグラフ
    bool positionsPending_ = false;  // ノードの位置をキャンバスへ写すか
    int navigateCountdown_ = 0;      // 全体が見えるように寄せるまでのフレーム
    int selectedNode_ = -1;          // 選んでいるノード
    bool openCreateMenu_ = false;    // 追加メニューを開くか
    ImVec2 createPosition_{};        // 追加する位置（キャンバス座標）
    int pendingNode_ = -1;           // ピンから空き地へ離したときのノード
    int pendingPin_ = -1;            // そのピン
    bool pendingOutput_ = false;     // それが出力ピンか
    std::string newName_ = "NewMaterial"; // 新規作成の名前
    bool showSource_ = false;        // 生成した HLSL を見せるか
    float inspectorWidth_ = 320.0f;  // 右側の幅
};

} // namespace Hagine
#endif // USE_IMGUI
