#pragma once
#include "ModelStructs.h"
#include <assimp/DefaultIOSystem.h>
#include <cstdint>
#include <string>
#include <vector>

namespace Hagine {
namespace ModelCache {

/// <summary>
/// Assimp が参照したファイルを記録する IOSystem
/// </summary>
class DependencyRecorder : public Assimp::DefaultIOSystem
{
  public:
    /// <summary>
    /// ファイルの存在確認（パスを記録）
    /// </summary>
    bool Exists(const char *pFile) const override;

    /// <summary>
    /// ファイルを開く（パスを記録）
    /// </summary>
    Assimp::IOStream *Open(const char *pFile, const char *pMode = "rb") override;

    /// <summary>
    /// 記録したパスを取得
    /// </summary>
    const std::vector<std::string> &GetPaths() const { return paths_; }

  private:
    /// <summary>
    /// 重複を除いてパスを記録
    /// </summary>
    void Record(const char *pFile) const;

    mutable std::vector<std::string> paths_; // 参照したファイル
};

/// <summary>
/// モデルの解析結果をキャッシュから読み込み
/// </summary>
/// <param name="filePath">モデルファイルのパス</param>
/// <param name="importFlags">Assimp の読み込み設定</param>
/// <param name="outData">解析結果</param>
/// <param name="outRawTexturePaths">マテリアルごとのモデルに書かれたテクスチャのパス</param>
/// <returns>使えるキャッシュがあったか</returns>
bool LoadModel(const std::string &filePath, uint32_t importFlags, ModelData &outData, std::vector<std::string> &outRawTexturePaths);

/// <summary>
/// モデルの解析結果をキャッシュへ保存
/// </summary>
/// <param name="filePath">モデルファイルのパス</param>
/// <param name="importFlags">Assimp の読み込み設定</param>
/// <param name="dependencyPaths">解析で参照したファイル</param>
/// <param name="data">解析結果</param>
/// <param name="rawTexturePaths">マテリアルごとのモデルに書かれたテクスチャのパス</param>
void SaveModel(const std::string &filePath, uint32_t importFlags, const std::vector<std::string> &dependencyPaths,
               const ModelData &data, const std::vector<std::string> &rawTexturePaths);

/// <summary>
/// アニメーションをキャッシュから読み込み
/// </summary>
/// <returns>使えるキャッシュがあったか</returns>
bool LoadAnimation(const std::string &filePath, Animation &outAnimation);

/// <summary>
/// アニメーションをキャッシュへ保存
/// </summary>
void SaveAnimation(const std::string &filePath, const std::vector<std::string> &dependencyPaths, const Animation &animation);

} // namespace ModelCache
} // namespace Hagine
