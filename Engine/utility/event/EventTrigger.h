#pragma once
#include "type/Vector3.h"
#include "type/Vector4.h"
#include <memory>
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <unordered_set>

namespace Hagine {
class ColliderBase;
class ViewProjection;

/// <summary>
/// イベントの範囲の形
/// </summary>
enum class EventShape
{
    Box,    // 箱（回転あり）
    Sphere, // 球
};

/// <summary>
/// 触れると発動するイベントの範囲（形の判定はコライダーで行う）
/// </summary>
class EventTrigger
{
  public:
    /// <summary>
    /// コンストラクタ
    /// </summary>
    /// <param name="name">イベント名</param>
    explicit EventTrigger(const std::string &name);

    /// <summary>
    /// デストラクタ
    /// </summary>
    ~EventTrigger();

    /// <summary>
    /// 位置・回転・大きさをコライダーへ反映
    /// </summary>
    void UpdateCollider();

    /// <summary>
    /// 範囲の線を描画
    /// </summary>
    /// <param name="viewProjection">ビュープロジェクション</param>
    /// <param name="color">線の色</param>
    void DebugDraw(const ViewProjection &viewProjection, const Vector4 &color);

    /// <summary>
    /// 設定を JSON へ書き出し
    /// </summary>
    nlohmann::json ToJson() const;

    /// <summary>
    /// JSON から設定を読み込み
    /// </summary>
    /// <param name="json">読み込み元</param>
    void FromJson(const nlohmann::json &json);

    /// ===================================================
    /// getter / setter
    /// ===================================================

    const std::string &GetName() const { return name_; }
    ColliderBase *GetCollider() const { return collider_.get(); }

    EventShape GetShape() const { return shape_; }
    void SetShape(EventShape shape);

    const Vector3 &GetPosition() const { return position_; }
    void SetPosition(const Vector3 &position) { position_ = position; }

    const Vector3 &GetRotation() const { return rotation_; }
    void SetRotation(const Vector3 &rotation) { rotation_ = rotation; }

    const Vector3 &GetSize() const { return size_; }
    void SetSize(const Vector3 &size) { size_ = size; }

    float GetRadius() const { return radius_; }
    void SetRadius(float radius) { radius_ = radius; }

    const std::unordered_set<std::string> &GetMask() const { return mask_; }
    void AddMask(const std::string &tag) { mask_.insert(tag); }
    void RemoveMask(const std::string &tag) { mask_.erase(tag); }

    bool IsEnabled() const { return isEnabled_; }
    void SetEnabled(bool enabled) { isEnabled_ = enabled; }

    bool IsOnce() const { return isOnce_; }
    void SetOnce(bool once) { isOnce_ = once; }

    bool IsInside() const { return !inside_.empty(); }
    bool IsEntered() const { return isEntered_; }
    bool IsExited() const { return isExited_; }
    bool HasFired() const { return hasFired_; }

    /// <summary>
    /// 発動の記録と中にいる物を破棄
    /// </summary>
    void Reset();

  private:
    friend class EventManager;

    /// <summary>
    /// 形に合わせてコライダーを作成
    /// </summary>
    void CreateCollider();

    // 設定
    std::string name_;                     // イベント名
    EventShape shape_ = EventShape::Box;   // 形
    Vector3 position_ = {0.0f, 0.0f, 0.0f}; // 中心の位置
    Vector3 rotation_ = {0.0f, 0.0f, 0.0f}; // 回転（ラジアン、箱のみ）
    Vector3 size_ = {1.0f, 1.0f, 1.0f};     // 一辺の長さ（箱のみ）
    float radius_ = 0.5f;                  // 半径（球のみ）
    std::unordered_set<std::string> mask_; // 反応するコライダーのタグ
    bool isEnabled_ = true;                // 判定するか
    bool isOnce_ = true;                   // 一度だけ発動するか

    // 状態
    std::unordered_set<ColliderBase *> inside_; // 中にいるコライダー
    bool isEntered_ = false;                   // このフレームに入ったか
    bool isExited_ = false;                    // このフレームに出たか
    bool hasFired_ = false;                    // 発動済みか

    std::unique_ptr<ColliderBase> collider_; // 形の判定に使うコライダー
};
} // namespace Hagine
