#include "EventTrigger.h"
#include "collider/type/OBBCollider.h"
#include "collider/type/SphereCollider.h"
#include "data/DataHandler.h"
#include "type/Quaternion.h"
#include <algorithm>
#include <numbers>
#include <vector>

namespace Hagine {
namespace {

constexpr float kDegToRad = std::numbers::pi_v<float> / 180.0f; // 度からラジアンへの変換
constexpr float kRadToDeg = 180.0f / std::numbers::pi_v<float>; // ラジアンから度への変換

// 形と保存名の対応
const char *ShapeName(EventShape shape)
{
    return shape == EventShape::Sphere ? "Sphere" : "Box";
}

EventShape ShapeFromName(const std::string &name)
{
    return name == "Sphere" ? EventShape::Sphere : EventShape::Box;
}

} // namespace

EventTrigger::EventTrigger(const std::string &name)
    : name_(name)
{
    CreateCollider();
}

EventTrigger::~EventTrigger() = default;

void EventTrigger::SetShape(EventShape shape)
{
    if (shape_ == shape)
    {
        return;
    }
    shape_ = shape;
    CreateCollider();
    Reset();
}

void EventTrigger::CreateCollider()
{
    // 形ごとのコライダーを作成
    if (shape_ == EventShape::Sphere)
    {
        collider_ = std::make_unique<SphereCollider>();
    }
    else
    {
        collider_ = std::make_unique<OBBCollider>();
    }
    collider_->SetName(name_);

    // 位置と回転は範囲の値を参照（回転はギズモの MakeRotateXYZ と同じ向きへ共役で変換）
    collider_->SetPositionGetter([this]() { return position_; });
    collider_->SetRotationGetter([this]() { return Quaternion::FromEulerAngles(rotation_).Conjugate(); });
    UpdateCollider();
}

void EventTrigger::UpdateCollider()
{
    // 大きさを反映
    if (shape_ == EventShape::Sphere)
    {
        static_cast<SphereCollider *>(collider_.get())->SetRadius(radius_);
    }
    else
    {
        static_cast<OBBCollider *>(collider_.get())->SetSize(size_);
    }
    collider_->UpdateWorldTransform();
}

void EventTrigger::DebugDraw(const ViewProjection &viewProjection, const Vector4 &color)
{
    UpdateCollider();
    collider_->SetDrawColor(color);
    collider_->DebugDraw(viewProjection);
}

void EventTrigger::Reset()
{
    inside_.clear();
    isEntered_ = false;
    isExited_ = false;
    hasFired_ = false;
}

nlohmann::json EventTrigger::ToJson() const
{
    // タグは名前順で保存
    std::vector<std::string> mask(mask_.begin(), mask_.end());
    std::sort(mask.begin(), mask.end());

    json data = json::object();
    data["name"] = name_;
    data["shape"] = ShapeName(shape_);
    data["position"] = position_;
    data["rotation"] = rotation_ * kRadToDeg;
    data["size"] = size_;
    data["radius"] = radius_;
    data["mask"] = mask;
    data["enabled"] = isEnabled_;
    data["once"] = isOnce_;
    return data;
}

void EventTrigger::FromJson(const nlohmann::json &data)
{
    if (!data.is_object())
    {
        return;
    }
    SetShape(ShapeFromName(data.value("shape", std::string(ShapeName(shape_)))));
    position_ = data.value("position", position_);
    rotation_ = data.value("rotation", rotation_ * kRadToDeg) * kDegToRad;
    size_ = data.value("size", size_);
    radius_ = data.value("radius", radius_);
    isEnabled_ = data.value("enabled", isEnabled_);
    isOnce_ = data.value("once", isOnce_);

    mask_.clear();
    if (data.contains("mask") && data["mask"].is_array())
    {
        for (const json &tag : data["mask"])
        {
            if (tag.is_string())
            {
                mask_.insert(tag.get<std::string>());
            }
        }
    }
    UpdateCollider();
}
} // namespace Hagine
