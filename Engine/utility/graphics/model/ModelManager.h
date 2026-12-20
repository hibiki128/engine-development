#pragma once
#include "map"
#include "memory"
#include "string"
#include <graphics/srv/SrvManager.h>
#include <model/Model.h>
#include <unordered_set>
#include <vector>

namespace Hagine {
class ModelManager
{
  private:
    ModelManager() = default;
    ~ModelManager() = default;
    ModelManager(ModelManager &) = default;
    ModelManager &operator=(ModelManager &) = default;

  public:
    /// <summary>
    /// 初期化
    /// </summary>
    /// <param name="pSrvManager">SRVマネージャー</param>
    /// <param name="modelCommon">モデル共通部（Framework が所有）</param>
    void Initialize(SrvManager *pSrvManager, ModelCommon *modelCommon);

    /// <summary>
    /// 終了
    /// </summary>
    void Finalize();

    /// <summary>
    /// シングルトンインスタンスの取得
    /// </summary>
    static ModelManager *GetInstance()
    {
        static ModelManager instance;
        return &instance;
    }

    /// <summary>
    /// キーの完全一致でモデルを取得（ファイルパスではなく LoadModel などの戻り値で引く）
    /// </summary>
    /// <param name="key">モデルのキー</param>
    /// <returns>Model*: 見つからなければ nullptr</returns>
    Model *FindModelByKey(const std::string &key) const;

    /// <summary>
    /// モデルファイルを読み込み、取得用のキーを返す（gltf は呼ぶたびに別の実体）
    /// </summary>
    /// <param name="filePath">models ルートからの相対パス</param>
    /// <returns>std::string: FindModelByKey に渡すキー</returns>
    std::string LoadModel(const std::string &filePath);

    /// <summary>
    /// フォルダ内のモデルとそのテクスチャを再帰的に全て読み込み
    /// </summary>
    /// <param name="folder">models ルートからの相対フォルダ（空なら models 全体）</param>
    /// <returns>int: 新しく読み込んだモデルの数</returns>
    int LoadAllModels(const std::string &folder = "");

    /// <summary>
    /// プリミティブモデルを作成（同じ形は実体を共有）
    /// </summary>
    /// <param name="type">プリミティブの種類</param>
    /// <param name="texPath">テクスチャのパス</param>
    std::string CreatePrimitiveModel(PrimitiveType type, std::string texPath);

    /// <summary>
    /// 形状パラメータ指定でプリミティブモデルを作成（同じ形は実体を共有）
    /// </summary>
    std::string CreatePrimitiveModel(PrimitiveType type, std::string texPath, const PrimitiveParams &params);

    /// <summary>
    /// 動的メッシュのモデルを作成（呼ぶたびに別の実体）
    /// </summary>
    /// <returns>std::string: 生成したモデルのキー</returns>
    std::string CreateDynamicModel(uint32_t vertexCapacity = 4096, uint32_t indexCapacity = 8192);

    /// <summary>
    /// GPU が中身を書くモデルを作成（呼ぶたびに別の実体）
    /// </summary>
    /// <param name="maxVertexCount">確保する頂点数の上限</param>
    /// <returns>std::string: 生成したモデルのキー</returns>
    std::string CreateGpuWritableModel(uint32_t maxVertexCount);

    /// <summary>
    /// モデルを一覧から外し、数フレーム後に実体を破棄
    /// </summary>
    /// <param name="key">破棄するモデルのキー</param>
    void RemoveModel(const std::string &key);

    /// <summary>
    /// 書き換わったモデルファイルを次の LoadModel で読み直す状態にする（ホットリロード用）
    /// </summary>
    /// <param name="filePath">models ルートからの相対パス</param>
    void ForgetModelFile(const std::string &filePath);

    /// <summary>
    /// 破棄待ちのモデルのうち GPU が使い終わった物を破棄（フレームの先頭で1回）
    /// </summary>
    void Update();

    /// <summary>
    /// プリミティブモデルの共有キーを生成
    /// </summary>
    /// <param name="type">プリミティブの種類</param>
    /// <returns>std::string: models_ のキー</returns>
    static std::string MakePrimitiveKey(PrimitiveType type);

    /// <summary>
    /// 形状パラメータ込みのプリミティブモデルの共有キーを生成
    /// </summary>
    /// <param name="type">プリミティブの種類</param>
    /// <param name="params">形状パラメータ</param>
    /// <returns>std::string: models_ のキー</returns>
    static std::string MakePrimitiveKey(PrimitiveType type, const PrimitiveParams &params);

  public:
    std::unordered_map<std::string, std::unique_ptr<Model>> models_; // キー → モデル

  private:
    /// <summary>
    /// 破棄待ちのモデル
    /// </summary>
    struct PendingRelease
    {
        std::unique_ptr<Model> model; // 破棄する実体
        int framesLeft = 0;           // 破棄までの残りフレーム数
    };

    /// <summary>
    /// モデルファイルのモデルを生成して一覧へ追加（解析済みならその結果を使用）
    /// </summary>
    /// <param name="filePath">models ルートからの相対パス</param>
    /// <param name="parsed">解析結果（nullptr ならファイルから読み込み）</param>
    /// <returns>std::string: FindModelByKey に渡すキー</returns>
    std::string AddFileModel(const std::string &filePath, Model::ParsedFile *parsed);

    static constexpr int kReleaseDelayFrames = 3; // 破棄まで待つフレーム数

    std::vector<PendingRelease> pendingRelease_;         // 破棄待ちの一覧
    std::unordered_set<std::string> preloadedGltfFiles_; // LoadAllModels で読み込み済みの gltf
    int gltfInstanceIndex_ = 0;                          // gltf の実体ごとのキーの通し番号

    ModelCommon *pModelCommon_ = nullptr;
    SrvManager *pSrvManager_ = nullptr;
};
} // namespace Hagine
