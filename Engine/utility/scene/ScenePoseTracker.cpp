#include "ScenePoseTracker.h"
#include "3d/object/base/BaseObject.h"
#include "3d/transform/WorldTransform.h"
#include "utility/data/DataHandler.h"
#include <cmath>

namespace Hagine {

namespace {
constexpr float kSameDistanceSq = 1e-8f; // 同じ位置・拡縮とみなす差（2乗）
constexpr float kSameRotationDot = 0.999999f; // 同じ回転とみなす内積
} // namespace

ScenePoseTracker *ScenePoseTracker::GetInstance()
{
    static ScenePoseTracker instance;
    return &instance;
}

void ScenePoseTracker::DetectEditorEdits(const std::unordered_map<std::string, BaseObject *> &objects)
{
    for (const auto &[name, object] : objects)
    {
        if (!object || !object->GetWorldTransform())
        {
            continue;
        }
        const Pose pose = ReadPose(*object);
        Entry *entry = Find(object);
        if (!entry)
        {
            // 初めて見た物は今の姿勢を開始時の姿勢にする
            entries_[object] = {object->GetName(), pose, pose, false};
            continue;
        }
        if (!IsSamePose(pose, entry->frame))
        {
            entry->edited = true;
        }
        entry->frame = pose;
    }
}

void ScenePoseTracker::RecordFramePoses(const std::unordered_map<std::string, BaseObject *> &objects)
{
    std::unordered_map<const BaseObject *, Entry> next;
    next.reserve(objects.size());
    for (const auto &[name, object] : objects)
    {
        if (!object || !object->GetWorldTransform())
        {
            continue;
        }
        const Pose pose = ReadPose(*object);
        Entry entry{object->GetName(), pose, pose, false};
        if (const Entry *previous = Find(object))
        {
            entry = *previous;
            entry.frame = pose;
        }
        next[object] = entry;
    }
    entries_ = std::move(next);
}

void ScenePoseTracker::ApplyStartPoses(nlohmann::json &objects) const
{
    // 名前から記録を引く
    std::unordered_map<std::string, const Entry *> byName;
    for (const auto &[object, entry] : entries_)
    {
        byName[entry.name] = &entry;
    }

    for (nlohmann::json &state : objects)
    {
        const auto it = byName.find(state.value("name", std::string()));
        if (it == byName.end() || it->second->edited || !state.contains("transform"))
        {
            continue;
        }
        nlohmann::json &transform = state["transform"];
        transform["translation"] = it->second->start.translation;
        transform["rotation"] = it->second->start.rotation;
        transform["scale"] = it->second->start.scale;
    }
}

void ScenePoseTracker::ApplyStartPosesByName(nlohmann::json &states) const
{
    if (!states.is_object())
    {
        return;
    }
    for (const auto &[object, entry] : entries_)
    {
        if (entry.edited || !states.contains(entry.name) || !states[entry.name].is_object())
        {
            continue;
        }
        nlohmann::json &state = states[entry.name];
        state["translation"] = entry.start.translation;
        state["rotation"] = entry.start.rotation;
        state["scale"] = entry.start.scale;
    }
}

void ScenePoseTracker::CommitSaved(const std::unordered_map<std::string, BaseObject *> &objects, bool keepStartPose)
{
    for (const auto &[name, object] : objects)
    {
        Entry *entry = object ? Find(object) : nullptr;
        if (!entry || (keepStartPose && !entry->edited))
        {
            continue;
        }
        entry->start = ReadPose(*object);
        entry->edited = false;
    }
}

int ScenePoseTracker::CountMovedByGame(const std::unordered_map<std::string, BaseObject *> &objects) const
{
    int count = 0;
    for (const auto &[name, object] : objects)
    {
        const Entry *entry = object ? Find(object) : nullptr;
        if (entry && !entry->edited && !IsSamePose(ReadPose(*object), entry->start))
        {
            ++count;
        }
    }
    return count;
}

void ScenePoseTracker::Clear()
{
    entries_.clear();
}

ScenePoseTracker::Pose ScenePoseTracker::ReadPose(BaseObject &object)
{
    const WorldTransform *transform = object.GetWorldTransform();
    return {transform->translation_, transform->quaternionRotation_, transform->scale_};
}

bool ScenePoseTracker::IsSamePose(const Pose &a, const Pose &b)
{
    return (a.translation - b.translation).LengthSq() <= kSameDistanceSq &&
           (a.scale - b.scale).LengthSq() <= kSameDistanceSq &&
           std::abs(a.rotation.Dot(b.rotation)) >= kSameRotationDot;
}

ScenePoseTracker::Entry *ScenePoseTracker::Find(const BaseObject *object)
{
    const auto it = entries_.find(object);
    return (it != entries_.end() && it->second.name == object->GetName()) ? &it->second : nullptr;
}

const ScenePoseTracker::Entry *ScenePoseTracker::Find(const BaseObject *object) const
{
    const auto it = entries_.find(object);
    return (it != entries_.end() && it->second.name == object->GetName()) ? &it->second : nullptr;
}

} // namespace Hagine
