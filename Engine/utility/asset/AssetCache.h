#pragma once
#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <string>
#include <type_traits>
#include <vector>

namespace Hagine {
namespace AssetCache {

/// <summary>
/// キャッシュの元になったファイルの状態
/// </summary>
struct Dependency
{
    std::string path{};    // ファイルのパス（UTF-8）
    bool exists = false;   // 存在の有無
    uint64_t size = 0;     // バイト数
    int64_t writeTime = 0; // 更新時刻
};

/// <summary>
/// ファイルの現在の状態を取得
/// </summary>
/// <param name="utf8Path">ファイルのパス（UTF-8）</param>
Dependency Capture(const std::string &utf8Path);

/// <summary>
/// キャッシュのルートフォルダを取得（Assets と同じ階層の Generated/AssetCache）
/// </summary>
std::filesystem::path Root();

/// <summary>
/// 一時ファイルを経由してファイルを書き込み
/// </summary>
/// <returns>書き込めたか</returns>
bool WriteFile(const std::filesystem::path &path, const void *data, size_t size);

/// <summary>
/// 元ファイルに対応するキャッシュファイルのパスを取得
/// </summary>
/// <param name="category">種類ごとのフォルダ名</param>
/// <param name="sourceKey">元ファイルのパスなど、キャッシュを区別する文字列</param>
std::filesystem::path PathFor(const std::string &category, const std::string &sourceKey);

/// <summary>
/// バイト列の 64bit ハッシュを算出
/// </summary>
uint64_t Hash(const void *data, size_t size, uint64_t seed = 0xcbf29ce484222325ull);

/// <summary>
/// キャッシュファイルへの書き込み
/// </summary>
class Writer
{
  public:
    /// <summary>
    /// 値をそのままのバイト列で追加
    /// </summary>
    template <class T>
    void Pod(const T &value)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        Bytes(&value, sizeof(T));
    }

    /// <summary>
    /// 要素数と要素のバイト列を追加
    /// </summary>
    template <class T>
    void PodVector(const std::vector<T> &values)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        Pod(static_cast<uint64_t>(values.size()));
        Bytes(values.data(), sizeof(T) * values.size());
    }

    /// <summary>
    /// 文字列を追加
    /// </summary>
    void String(const std::string &value);

    /// <summary>
    /// バイト列を追加
    /// </summary>
    void Bytes(const void *data, size_t size);

    /// <summary>
    /// 依存ファイルの状態と中身をファイルへ保存
    /// </summary>
    /// <param name="path">保存先</param>
    /// <param name="kind">データの種類</param>
    /// <param name="variant">書式の版や読み込み設定（違えば読み直し）</param>
    /// <param name="dependencies">元になったファイルの状態</param>
    /// <returns>保存できたか</returns>
    bool Save(const std::filesystem::path &path, uint32_t kind, uint64_t variant, const std::vector<Dependency> &dependencies) const;

  private:
    std::vector<std::byte> payload_; // 中身
};

/// <summary>
/// キャッシュファイルからの読み込み
/// </summary>
class Reader
{
  public:
    /// <summary>
    /// ファイルを読み込み、依存ファイルが保存時から変わっていないかを確認
    /// </summary>
    /// <param name="path">キャッシュファイル</param>
    /// <param name="kind">データの種類</param>
    /// <param name="variant">書式の版や読み込み設定</param>
    /// <returns>使えるキャッシュか</returns>
    bool Open(const std::filesystem::path &path, uint32_t kind, uint64_t variant);

    /// <summary>
    /// 値を取り出し
    /// </summary>
    template <class T>
    bool Pod(T &out)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        return Bytes(&out, sizeof(T));
    }

    /// <summary>
    /// 要素数と要素を取り出し
    /// </summary>
    template <class T>
    bool PodVector(std::vector<T> &out)
    {
        static_assert(std::is_trivially_copyable_v<T>);
        uint64_t count = 0;
        if (!Pod(count) || count > Remaining() / (std::max<size_t>)(sizeof(T), 1))
        {
            return false;
        }
        out.resize(static_cast<size_t>(count));
        return Bytes(out.data(), sizeof(T) * out.size());
    }

    /// <summary>
    /// 文字列を取り出し
    /// </summary>
    bool String(std::string &out);

    /// <summary>
    /// バイト列を取り出し
    /// </summary>
    bool Bytes(void *out, size_t size);

    /// <summary>
    /// 中身を全部読み終えたか
    /// </summary>
    bool AtEnd() const { return position_ == end_; }

  private:
    /// <summary>
    /// 残りのバイト数を取得
    /// </summary>
    size_t Remaining() const { return end_ - position_; }

    std::vector<std::byte> data_; // ファイルの中身
    size_t position_ = 0;         // 読み込み位置
    size_t end_ = 0;              // 読み込みの終端
};

} // namespace AssetCache
} // namespace Hagine
