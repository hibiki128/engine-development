#pragma once
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <type/Quaternion.h>
#include <type/Vector3.h>
#include <unordered_map>

namespace Hagine {
class BaseObject;

/// <summary>
/// オブジェクトの姿勢を記録し、エディタで動かした物とゲームで動いた物を区別するクラス
/// </summary>
class ScenePoseTracker
{
  public:
    /// <summary>
    /// オブジェクトの姿勢（親からの相対）
    /// </summary>
    struct Pose
    {
        Vector3 translation = {0.0f, 0.0f, 0.0f}; // 位置
        Quaternion rotation;                      // 回転
        Vector3 scale = {1.0f, 1.0f, 1.0f};       // 拡縮
    };

    /// <summary>
    /// インスタンスを取得
    /// </summary>
    static ScenePoseTracker *GetInstance();

    /// <summary>
    /// 前回の記録から姿勢が変わった物をエディタで動かした物として記録（ゲームの更新の前に呼ぶ）
    /// </summary>
    void DetectEditorEdits(const std::unordered_map<std::string, BaseObject *> &objects);

    /// <summary>
    /// ゲームの更新を終えた姿勢を記録（初めて見た物はシーン開始時の姿勢にも記録）
    /// </summary>
    void RecordFramePoses(const std::unordered_map<std::string, BaseObject *> &objects);

    /// <summary>
    /// シーン保存の JSON のうち、エディタで動かしていない物の姿勢をシーン開始時の姿勢へ置き換え
    /// </summary>
    /// <param name="objects">BaseObjectManager::SerializeSceneObjects の結果</param>
    void ApplyStartPoses(nlohmann::json &objects) const;

    /// <summary>
    /// 名前ごとの状態（BaseObjectManager::CaptureUndoState の形）のうち、エディタで動かしていない物の姿勢をシーン開始時の姿勢へ置き換え
    /// </summary>
    void ApplyStartPosesByName(nlohmann::json &states) const;

    /// <summary>
    /// 保存した姿勢をシーン開始時の姿勢として記録し直す
    /// </summary>
    /// <param name="objects">保存したオブジェクト</param>
    /// <param name="keepStartPose">エディタで動かしていない物を開始時の姿勢のまま保存したか</param>
    void CommitSaved(const std::unordered_map<std::string, BaseObject *> &objects, bool keepStartPose);

    /// <summary>
    /// シーン開始時の姿勢から動いた物のうち、エディタで動かしていない物の数を取得
    /// </summary>
    int CountMovedByGame(const std::unordered_map<std::string, BaseObject *> &objects) const;

    /// <summary>
    /// 記録を消去
    /// </summary>
    void Clear();

  private:
    /// <summary>
    /// 1体ぶんの記録
    /// </summary>
    struct Entry
    {
        std::string name;    // 名前（ポインタの使い回しの判定）
        Pose start;          // シーン開始時の姿勢
        Pose frame;          // ゲームの更新を終えた姿勢
        bool edited = false; // エディタで動かしたか
    };

    /// <summary>
    /// オブジェクトの今の姿勢を取得
    /// </summary>
    static Pose ReadPose(BaseObject &object);

    /// <summary>
    /// 2つの姿勢が同じかを判定
    /// </summary>
    static bool IsSamePose(const Pose &a, const Pose &b);

    /// <summary>
    /// オブジェクトの記録を取得（無い・別の物なら nullptr）
    /// </summary>
    Entry *Find(const BaseObject *object);
    const Entry *Find(const BaseObject *object) const;

    std::unordered_map<const BaseObject *, Entry> entries_; // オブジェクトごとの記録
};

} // namespace Hagine
