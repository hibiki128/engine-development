#pragma once
#include "MyMath.h"
#include "type/Quaternion.h"
#include "type/Vector3.h"
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Hagine {

/// <summary>
/// コライダーのタグを一元管理するシングルトン（登録・削除・存在確認）
/// </summary>
class ColliderTagManager
{
  public:
    /// ===================================================
    /// public method
    /// ===================================================

    /// <summary>
    /// インスタンスを取得
    /// </summary>
    /// <returns>ColliderTagManager*: シングルトンインスタンス</returns>
    static ColliderTagManager *GetInstance()
    {
        static ColliderTagManager instance;
        return &instance;
    }

    /// <summary>
    /// タグを追加
    /// </summary>
    /// <param name="tag">追加するタグ名</param>
    void AddTag(const std::string &tag)
    {
        if (!tag.empty())
        {
            availableTags_.insert(tag);
        }
    }

    /// <summary>
    /// タグを削除
    /// </summary>
    /// <param name="tag">削除するタグ名</param>
    void RemoveTag(const std::string &tag)
    {
        availableTags_.erase(tag);
    }

    /// <summary>
    /// 全タグを取得
    /// </summary>
    /// <returns>const std::unordered_set&lt;std::string&gt;&: 登録済みタグの集合</returns>
    const std::unordered_set<std::string> &GetAllTags() const
    {
        return availableTags_;
    }

    /// <summary>
    /// タグが存在するか確認
    /// </summary>
    /// <param name="tag">確認するタグ名</param>
    /// <returns>bool: 存在すれば true</returns>
    bool HasTag(const std::string &tag) const
    {
        return availableTags_.find(tag) != availableTags_.end();
    }

    /// <summary>
    /// タグ名に対応する番号を取得（未採番なら採番）
    /// </summary>
    /// <param name="tag">タグ名</param>
    /// <returns>uint32_t: タグの番号</returns>
    uint32_t GetTagId(const std::string &tag)
    {
        std::lock_guard<std::mutex> lock(tagIdMutex_);
        auto it = tagIds_.find(tag);
        if (it != tagIds_.end())
        {
            return it->second;
        }
        const uint32_t id = static_cast<uint32_t>(tagIds_.size());
        tagIds_.emplace(tag, id);
        return id;
    }

    /// <summary>
    /// エンジン組み込みタグを登録（ゲーム固有のタグは RegisterGameTags で登録）
    /// </summary>
    void InitializeDefaultTags()
    {
        for (const char *tag : kBuiltInTags)
        {
            AddTag(tag);
        }
    }

    /// <summary>
    /// ゲーム固有のタグをまとめて登録（ゲーム側の初期化で呼び出し）
    /// </summary>
    /// <param name="tags">登録するタグ名の一覧</param>
    void RegisterGameTags(const std::vector<std::string> &tags)
    {
        for (const std::string &tag : tags)
        {
            AddTag(tag);
        }
    }

    /// <summary>
    /// 新規コライダーの既定の衝突マスクを設定（エディタでの追加・レベルデータ読み込みの初期値）
    /// </summary>
    /// <param name="masks">既定の衝突マスクに使うタグ名の一覧</param>
    void SetDefaultCollisionMasks(const std::vector<std::string> &masks)
    {
        defaultCollisionMasks_ = masks;
        // マスクのタグも登録
        RegisterGameTags(masks);
    }

    /// <summary>
    /// 既定の衝突マスクを取得（未設定なら空）
    /// </summary>
    /// <returns>const std::vector&lt;std::string&gt;&: 既定の衝突マスク</returns>
    const std::vector<std::string> &GetDefaultCollisionMasks() const
    {
        return defaultCollisionMasks_;
    }

    /// <summary>
    /// エンジン組み込みタグか判定（UI から削除不可）
    /// </summary>
    /// <param name="tag">判定するタグ名</param>
    /// <returns>bool: 組み込みタグなら true</returns>
    static bool IsBuiltInTag(const std::string &tag)
    {
        for (const char *builtIn : kBuiltInTags)
        {
            if (tag == builtIn)
            {
                return true;
            }
        }
        return false;
    }

#ifdef USE_IMGUI
    /// <summary>
    /// ImGuiでタグ管理UIを表示
    /// </summary>
    void ImGuiTagManager();
#endif

  private:
    /// ===================================================
    /// private method
    /// ===================================================

    /// <summary>
    /// コンストラクタ（デフォルトタグを初期化）
    /// </summary>
    ColliderTagManager()
    {
        InitializeDefaultTags();
    }

    /// <summary>
    /// デストラクタ
    /// </summary>
    ~ColliderTagManager() = default;
    ColliderTagManager(const ColliderTagManager &) = delete;
    ColliderTagManager &operator=(const ColliderTagManager &) = delete;

    /// ===================================================
    /// private variables
    /// ===================================================

    static constexpr const char *kBuiltInTags[] = {"None", "Environment"}; // エンジン組み込みの汎用タグ

    std::unordered_set<std::string> availableTags_;         // 利用可能なタグの集合
    std::vector<std::string> defaultCollisionMasks_;        // 新規コライダーの既定衝突マスク
    std::unordered_map<std::string, uint32_t> tagIds_;      // タグ名ごとの番号（削除後も維持）
    std::mutex tagIdMutex_;                                 // 採番の排他
};
} // namespace Hagine
