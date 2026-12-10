#pragma once
#include <any>
#include <string>
#include <unordered_map>

namespace Hagine {

/// <summary>
/// シーンをまたいで値を受け渡す保管庫（キーと値の組、シーンの切り替えでは消えない）
/// </summary>
class SceneData
{
  public:
    /// <summary>
    /// インスタンスを取得
    /// </summary>
    static SceneData *GetInstance();

    /// <summary>
    /// 値を保存（同じキーは上書き）
    /// </summary>
    /// <param name="key">キー</param>
    /// <param name="value">保存する値</param>
    template <class T>
    void Set(const std::string &key, const T &value)
    {
        values_[key] = value;
    }

    /// <summary>
    /// 文字列を保存（std::string として保存）
    /// </summary>
    /// <param name="key">キー</param>
    /// <param name="value">保存する文字列</param>
    void Set(const std::string &key, const char *value) { values_[key] = std::string(value); }

    /// <summary>
    /// 値を取得（無いときと型が違うときは既定値）
    /// </summary>
    /// <param name="key">キー</param>
    /// <param name="defaultValue">既定値</param>
    template <class T>
    T Get(const std::string &key, const T &defaultValue = T{}) const
    {
        const T *pValue = Find<T>(key);
        return pValue ? *pValue : defaultValue;
    }

    /// <summary>
    /// 値のポインタを取得（無いときと型が違うときは nullptr）
    /// </summary>
    /// <param name="key">キー</param>
    template <class T>
    T *Find(const std::string &key)
    {
        const auto it = values_.find(key);
        if (it == values_.end())
        {
            return nullptr;
        }
        T *pValue = std::any_cast<T>(&it->second);
        if (!pValue)
        {
            WarnTypeMismatch(key);
        }
        return pValue;
    }

    /// <summary>
    /// 値のポインタを取得（無いときと型が違うときは nullptr）
    /// </summary>
    /// <param name="key">キー</param>
    template <class T>
    const T *Find(const std::string &key) const
    {
        return const_cast<SceneData *>(this)->Find<T>(key);
    }

    /// <summary>
    /// キーがあるかを判定
    /// </summary>
    /// <param name="key">キー</param>
    bool Has(const std::string &key) const { return values_.contains(key); }

    /// <summary>
    /// 値を削除
    /// </summary>
    /// <param name="key">キー</param>
    void Remove(const std::string &key) { values_.erase(key); }

    /// <summary>
    /// 全ての値を削除
    /// </summary>
    void Clear() { values_.clear(); }

  private:
    SceneData() = default;
    ~SceneData() = default;
    SceneData(const SceneData &) = delete;
    SceneData &operator=(const SceneData &) = delete;

    /// <summary>
    /// 型が違うときの警告をログへ出力
    /// </summary>
    /// <param name="key">キー</param>
    void WarnTypeMismatch(const std::string &key) const;

    std::unordered_map<std::string, std::any> values_; // キーごとの値
};
} // namespace Hagine
