#include "AssetCache.h"
#include <asset/AssetPath.h>
#include <format>
#include <fstream>

namespace Hagine {
namespace AssetCache {
namespace {

constexpr uint32_t kMagic = 0x43414748; // "HGAC"

/// <summary>
/// UTF-8 の文字列から path を作成
/// </summary>
std::filesystem::path Utf8Path(const std::string &utf8)
{
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}


/// <summary>
/// ファイル全体を読み込み
/// </summary>
bool ReadWholeFile(const std::filesystem::path &path, std::vector<std::byte> &out)
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    if (!file)
    {
        return false;
    }
    const std::streamsize size = file.tellg();
    if (size <= 0)
    {
        return false;
    }
    out.resize(static_cast<size_t>(size));
    file.seekg(0);
    return static_cast<bool>(file.read(reinterpret_cast<char *>(out.data()), size));
}

} // namespace

std::filesystem::path Root()
{
    const std::string &appRoot = AssetPath::AppRoot();
    const std::string kAssetsDir = "Assets/";
    const size_t pos = appRoot.rfind(kAssetsDir);
    const std::string parent = (pos != std::string::npos && pos + kAssetsDir.size() == appRoot.size()) ? appRoot.substr(0, pos) : appRoot;
    return Utf8Path(parent) / "Generated" / "AssetCache";
}

bool WriteFile(const std::filesystem::path &path, const void *data, size_t size)
{
    std::error_code error;
    std::filesystem::create_directories(path.parent_path(), error);

    // 一時ファイルへ書いてから置き換え
    std::filesystem::path temporary = path;
    temporary += std::format(L".{}.{}.tmp", GetCurrentProcessId(), GetCurrentThreadId());
    {
        std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
        if (!file)
        {
            return false;
        }
        file.write(static_cast<const char *>(data), static_cast<std::streamsize>(size));
        if (!file)
        {
            file.close();
            std::filesystem::remove(temporary, error);
            return false;
        }
    }
    std::filesystem::rename(temporary, path, error);
    if (error)
    {
        std::filesystem::remove(temporary, error);
        return false;
    }
    return true;
}

Dependency Capture(const std::string &utf8Path)
{
    Dependency dependency;
    dependency.path = utf8Path;

    std::error_code error;
    const std::filesystem::path path = Utf8Path(utf8Path);
    const uint64_t size = std::filesystem::file_size(path, error);
    if (error)
    {
        return dependency;
    }
    const std::filesystem::file_time_type writeTime = std::filesystem::last_write_time(path, error);
    if (error)
    {
        return dependency;
    }
    dependency.exists = true;
    dependency.size = size;
    dependency.writeTime = writeTime.time_since_epoch().count();
    return dependency;
}

uint64_t Hash(const void *data, size_t size, uint64_t seed)
{
    // FNV-1a
    const auto *bytes = static_cast<const unsigned char *>(data);
    uint64_t hash = seed;
    for (size_t i = 0; i < size; ++i)
    {
        hash ^= bytes[i];
        hash *= 0x100000001b3ull;
    }
    return hash;
}

std::filesystem::path PathFor(const std::string &category, const std::string &sourceKey)
{
    std::string normalized = sourceKey;
    std::replace(normalized.begin(), normalized.end(), '\\', '/');
    const uint64_t hash = Hash(normalized.data(), normalized.size());

    // ファイル名に使えない文字を置き換えた末尾の名前
    std::string name = normalized.substr(normalized.find_last_of('/') + 1);
    for (char &c : name)
    {
        if (std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos)
        {
            c = '_';
        }
    }
    return Root() / Utf8Path(category) / Utf8Path(std::format("{}_{:016x}.bin", name, hash));
}

void Writer::String(const std::string &value)
{
    Pod(static_cast<uint32_t>(value.size()));
    Bytes(value.data(), value.size());
}

void Writer::Bytes(const void *data, size_t size)
{
    if (size == 0)
    {
        return;
    }
    const auto *bytes = static_cast<const std::byte *>(data);
    payload_.insert(payload_.end(), bytes, bytes + size);
}

bool Writer::Save(const std::filesystem::path &path, uint32_t kind, uint64_t variant, const std::vector<Dependency> &dependencies) const
{
    // 見出し（種類・版・依存ファイルの状態・中身の長さ）
    Writer header;
    header.Pod(kMagic);
    header.Pod(kind);
    header.Pod(variant);
    header.Pod(static_cast<uint32_t>(dependencies.size()));
    for (const Dependency &dependency : dependencies)
    {
        header.String(dependency.path);
        header.Pod(static_cast<uint8_t>(dependency.exists ? 1 : 0));
        header.Pod(dependency.size);
        header.Pod(dependency.writeTime);
    }
    header.Pod(static_cast<uint64_t>(payload_.size()));

    // 見出しと中身を続けて書き込み
    std::vector<std::byte> bytes;
    bytes.reserve(header.payload_.size() + payload_.size());
    bytes.insert(bytes.end(), header.payload_.begin(), header.payload_.end());
    bytes.insert(bytes.end(), payload_.begin(), payload_.end());
    return WriteFile(path, bytes.data(), bytes.size());
}

bool Reader::Open(const std::filesystem::path &path, uint32_t kind, uint64_t variant)
{
    data_.clear();
    position_ = 0;
    end_ = 0;
    if (!ReadWholeFile(path, data_))
    {
        return false;
    }
    end_ = data_.size();

    // 種類と版の確認
    uint32_t magic = 0;
    uint32_t fileKind = 0;
    uint64_t fileVariant = 0;
    uint32_t dependencyCount = 0;
    if (!Pod(magic) || magic != kMagic || !Pod(fileKind) || fileKind != kind ||
        !Pod(fileVariant) || fileVariant != variant || !Pod(dependencyCount))
    {
        return false;
    }

    // 依存ファイルが保存時から変わっていないかを確認
    for (uint32_t i = 0; i < dependencyCount; ++i)
    {
        Dependency saved;
        uint8_t exists = 0;
        if (!String(saved.path) || !Pod(exists) || !Pod(saved.size) || !Pod(saved.writeTime))
        {
            return false;
        }
        const Dependency current = Capture(saved.path);
        if (current.exists != (exists != 0) || current.size != saved.size || current.writeTime != saved.writeTime)
        {
            return false;
        }
    }

    // 中身の長さの確認
    uint64_t payloadSize = 0;
    return Pod(payloadSize) && payloadSize == Remaining();
}

bool Reader::String(std::string &out)
{
    uint32_t size = 0;
    if (!Pod(size) || size > Remaining())
    {
        return false;
    }
    out.resize(size);
    return Bytes(out.data(), size);
}

bool Reader::Bytes(void *out, size_t size)
{
    if (size > Remaining())
    {
        return false;
    }
    if (size != 0)
    {
        std::memcpy(out, data_.data() + position_, size);
        position_ += size;
    }
    return true;
}

} // namespace AssetCache
} // namespace Hagine
