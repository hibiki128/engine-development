#pragma once
#include "EventTrigger.h"
#include <functional>
#include <memory>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Hagine {
class ColliderBase;
class ViewProjection;

/// <summary>
/// シーンに置いたイベントの範囲の判定と、名前での問い合わせを管理するクラス
/// </summary>
class EventManager
{
  public:
    using Callback = std::function<void(ColliderBase *pOther)>; // 入った・出たときに呼ぶ処理

    /// <summary>
    /// インスタンスを取得
    /// </summary>
    static EventManager *GetInstance();

    /// ===================================================
    /// ゲーム側から使う関数
    /// ===================================================

    /// <summary>
    /// このフレームに入ったか（発動した瞬間）を判定
    /// </summary>
    /// <param name="name">イベント名</param>
    bool IsEntered(const std::string &name) const;

    /// <summary>
    /// 中にいるかを判定
    /// </summary>
    /// <param name="name">イベント名</param>
    bool IsInside(const std::string &name) const;

    /// <summary>
    /// このフレームに出たかを判定
    /// </summary>
    /// <param name="name">イベント名</param>
    bool IsExited(const std::string &name) const;

    /// <summary>
    /// 入ったときに呼ぶ処理を設定（シーンが変わると破棄）
    /// </summary>
    /// <param name="name">イベント名</param>
    /// <param name="callback">呼ぶ処理（引数は入ってきたコライダー）</param>
    void SetOnEnter(const std::string &name, Callback callback);

    /// <summary>
    /// 出たときに呼ぶ処理を設定（シーンが変わると破棄）
    /// </summary>
    /// <param name="name">イベント名</param>
    /// <param name="callback">呼ぶ処理（引数は出ていったコライダー、破棄済みなら nullptr）</param>
    void SetOnExit(const std::string &name, Callback callback);

    /// <summary>
    /// 判定の有効・無効を設定
    /// </summary>
    /// <param name="name">イベント名</param>
    /// <param name="enabled">判定するなら true</param>
    void SetEnabled(const std::string &name, bool enabled);

    /// <summary>
    /// 発動の記録を破棄（一度きりのイベントも再び発動可能）
    /// </summary>
    /// <param name="name">イベント名</param>
    void Reset(const std::string &name);

    /// <summary>
    /// 名前でイベントの範囲を取得
    /// </summary>
    /// <param name="name">イベント名</param>
    /// <returns>EventTrigger*: 見つからなければ nullptr</returns>
    EventTrigger *Find(const std::string &name) const;

    /// ===================================================
    /// エンジン側から使う関数
    /// ===================================================

    /// <summary>
    /// 全イベントの判定（シーンの更新の前に呼ぶ）
    /// </summary>
    void Update();

    /// <summary>
    /// イベントの範囲と呼ぶ処理を全て破棄（シーンの切り替えで呼ぶ）
    /// </summary>
    void Clear();

    /// <summary>
    /// 範囲の線を描画
    /// </summary>
    /// <param name="viewProjection">ビュープロジェクション</param>
    void DebugDraw(const ViewProjection &viewProjection);

    /// <summary>
    /// 全イベントの範囲を JSON へ書き出し（シーンファイル用）
    /// </summary>
    nlohmann::json ToJson() const;

    /// <summary>
    /// JSON からイベントの範囲を作り直し（呼ぶ処理は維持）
    /// </summary>
    /// <param name="json">読み込み元（配列）</param>
    void FromJson(const nlohmann::json &json);

#ifdef USE_IMGUI
    /// <summary>
    /// イベントの一覧と詳細の編集 UI
    /// </summary>
    void DrawImGui();

    /// <summary>
    /// イベント窓を描画（閉じている間は何もしない）
    /// </summary>
    void DrawWindow();

    /// <summary>
    /// イベント窓の表示フラグを取得（表示メニューと結び付け）
    /// </summary>
    bool *GetWindowOpenFlag() { return &isWindowOpen_; }
#endif // USE_IMGUI

  private:
    EventManager() = default;
    ~EventManager() = default;
    EventManager(const EventManager &) = delete;
    EventManager &operator=(const EventManager &) = delete;

    /// <summary>
    /// 入った・出たときに呼ぶ処理の予約
    /// </summary>
    struct FiredEvent
    {
        std::string name;               // イベント名
        bool isEnter = false;           // 入ったか（false なら出た）
        ColliderBase *pOther = nullptr; // 相手のコライダー
    };

    /// <summary>
    /// 1つのイベントの範囲の判定
    /// </summary>
    /// <param name="trigger">判定するイベントの範囲</param>
    /// <param name="outFired">呼ぶ処理の予約の追加先</param>
    void UpdateTrigger(EventTrigger &trigger, std::vector<FiredEvent> &outFired);

    /// <summary>
    /// 使われていない名前を作成
    /// </summary>
    /// <param name="baseName">元にする名前</param>
    std::string MakeUniqueName(const std::string &baseName) const;

#ifdef USE_IMGUI
    /// <summary>
    /// ギズモの登録名を作成
    /// </summary>
    /// <param name="name">イベント名</param>
    static std::string GizmoName(const std::string &name) { return "Event: " + name; }

    /// <summary>
    /// 削除の予約とギズモの登録し直しを反映（UI の描画中以外で呼ぶ）
    /// </summary>
    void ProcessPendingEdits();

    /// <summary>
    /// 全イベントの範囲をギズモへ登録し直し
    /// </summary>
    void SyncGizmo();

    /// <summary>
    /// ギズモの登録を全て解除
    /// </summary>
    void UnregisterAllGizmo();

    /// <summary>
    /// イベントの範囲を追加
    /// </summary>
    void AddTrigger();

    /// <summary>
    /// 1つのイベントの詳細の編集 UI
    /// </summary>
    /// <param name="trigger">編集するイベントの範囲</param>
    void DrawTriggerDetail(EventTrigger &trigger);

    /// <summary>
    /// 反応するタグの選択 UI
    /// </summary>
    /// <param name="trigger">編集するイベントの範囲</param>
    void DrawMaskEditor(EventTrigger &trigger);

    /// <summary>
    /// 名前の変更（重なる名前は番号を付ける）
    /// </summary>
    /// <param name="trigger">変更するイベントの範囲</param>
    /// <param name="newName">新しい名前</param>
    void Rename(EventTrigger &trigger, const std::string &newName);

    /// <summary>
    /// ギズモで選んだイベントを一覧でも選択
    /// </summary>
    void FollowGizmoSelection();
#endif // USE_IMGUI

    std::vector<std::unique_ptr<EventTrigger>> triggers_; // イベントの範囲
    std::unordered_map<std::string, Callback> onEnter_;   // 入ったときに呼ぶ処理（イベント名ごと）
    std::unordered_map<std::string, Callback> onExit_;    // 出たときに呼ぶ処理（イベント名ごと）

#ifdef USE_IMGUI
    bool isWindowOpen_ = false;                                        // イベント窓を開いているか
    bool isVisible_ = true;                                            // 範囲の線を表示するか
    EventTrigger *pSelected_ = nullptr;                                // 一覧で選んでいるイベント
    EventTrigger *pPendingDelete_ = nullptr;                           // 次に消すイベント
    std::string renameBuffer_;                                         // 名前の入力欄
    const EventTrigger *pRenameTarget_ = nullptr;                      // 名前の入力欄の対象
    bool isGizmoDirty_ = false;                                        // ギズモの登録し直しが必要か
    std::vector<std::pair<std::string, EventTrigger *>> gizmoEntries_; // ギズモへ登録した名前と対象
#endif // USE_IMGUI
};
} // namespace Hagine
