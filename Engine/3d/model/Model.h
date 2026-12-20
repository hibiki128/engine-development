#pragma once
#include "material/Material.h"
#include "mesh/Mesh.h"
#include "ModelCommon.h"
#include "object/Object3dCommon.h"
#include "animation/Animator.h"
#include "animation/Bone.h"
#include "animation/Skin.h"
#include "array"
#include "assimp/Importer.hpp"
#include "assimp/postprocess.h"
#include "assimp/scene.h"
#include "map"
#include "span"
#include "type/Matrix4x4.h"
#include "type/Quaternion.h"
#include "type/Vector2.h"
#include "type/Vector3.h"
#include "type/Vector4.h"
#include <graphics/srv/SrvManager.h>
#include <primitive/PrimitiveModel.h>
#include <transform/ObjColor.h>
#include <filesystem>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>

namespace Hagine {

/// <summary>
/// 3Dモデルのメッシュ・マテリアル・アニメーションの管理
/// </summary>
class Model
{
  public:
    /// <summary>
    /// モデルファイルの解析結果（GPU リソースは未作成）
    /// </summary>
    struct ParsedFile
    {
        ModelData data;                              // 解析結果
        std::filesystem::file_time_type writeTime{}; // 解析時のファイルの更新時刻
        bool hasWriteTime = false;                   // 更新時刻を取得できたか
        std::string failReason;                      // 読み込み失敗の理由
        std::string failHint;                        // 読み込み失敗時の対処の案内
    };

    /// <summary>
    /// 初期化
    /// </summary>
    /// <param name="modelCommon">モデル共通クラス</param>
    void Initialize(ModelCommon *modelCommon);

    /// <summary>
    /// モデルファイルからモデルを作成
    /// </summary>
    /// <param name="directorypath">ディレクトリパス</param>
    /// <param name="filename">ファイル名</param>
    void CreateModel(const std::string &directorypath, const std::string &filename);

    /// <summary>
    /// モデルファイルを解析（GPU を使わないため別スレッドから呼び出し可能）
    /// </summary>
    /// <param name="directorypath">ディレクトリパス</param>
    /// <param name="filename">ファイル名</param>
    /// <returns>ParsedFile: 解析結果</returns>
    static ParsedFile ParseFile(const std::string &directorypath, const std::string &filename);

    /// <summary>
    /// 解析済みの結果からモデルを作成（メインスレッド専用）
    /// </summary>
    /// <param name="directorypath">ディレクトリパス</param>
    /// <param name="filename">ファイル名</param>
    /// <param name="parsed">ParseFile の結果</param>
    void CreateModelFromParsed(const std::string &directorypath, const std::string &filename, ParsedFile &&parsed);

    /// <summary>
    /// 同じファイルの共有できる読み込み結果があるか
    /// </summary>
    /// <param name="directorypath">ディレクトリパス</param>
    /// <param name="filename">ファイル名</param>
    static bool HasSharedSource(const std::string &directorypath, const std::string &filename);

    /// <summary>
    /// 同じファイルの体同士で共有している読み込み結果を破棄（ホットリロード用）
    /// </summary>
    /// <param name="filename">models ルートからの相対パス（CreateModel の filename と同じ物）</param>
    static void ForgetSharedSource(const std::string &filename);

    /// <summary>
    /// プリミティブモデル作成
    /// </summary>
    /// <param name="type">プリミティブタイプ</param>
    /// <param name="texPath">テクスチャパス</param>
    void CreatePrimitiveModel(const PrimitiveType &type, std::string texPath);

    /// <summary>
    /// 形状パラメータ指定でプリミティブモデル作成
    /// </summary>
    void CreatePrimitiveModel(const PrimitiveType &type, std::string texPath, const PrimitiveParams &params);

    /// <summary>
    /// 頂点数が毎回変わる動的メッシュのモデルを作成（中身は RebuildDynamicMesh で設定）
    /// </summary>
    /// <param name="vertexCapacity">最初に確保する頂点数</param>
    /// <param name="indexCapacity">最初に確保するインデックス数</param>
    void CreateDynamicModel(uint32_t vertexCapacity = 4096, uint32_t indexCapacity = 8192);

    /// <summary>
    /// 動的メッシュの中身を差し替え（1フレームに1回まで）
    /// </summary>
    /// <param name="data">新しいメッシュデータ（ムーブ）</param>
    void RebuildDynamicMesh(MeshData &&data);

    /// <summary>
    /// GPU が中身を書くモデルを作成（書き込み先は GetGpuVertexResource で取得）
    /// </summary>
    /// <param name="maxVertexCount">確保する頂点数の上限</param>
    void CreateGpuWritableModel(uint32_t maxVertexCount);

    /// <summary>
    /// GPU が書き込む頂点バッファを取得（CreateGpuWritableModel で作った場合のみ）
    /// </summary>
    ID3D12Resource *GetGpuVertexResource() const;

    /// <summary>
    /// GPU モデルの頂点数を取得（GPU モデルでなければ 0）
    /// </summary>
    uint32_t GetGpuVertexCapacity() const;

    /// <summary>
    /// スキニングを1体分実行
    /// </summary>
    void Update();

    /// <summary>
    /// まとめてスキニングする1段目（出力頂点バッファを頂点バッファから UAV へ遷移）
    /// </summary>
    /// <param name="outBarriers">遷移の追加先</param>
    void AppendSkinningBeginBarrier(std::vector<D3D12_RESOURCE_BARRIER> &outBarriers);

    /// <summary>
    /// まとめてスキニングする2段目（コンピュートシェーダーを実行）
    /// </summary>
    void DispatchSkinning(ID3D12GraphicsCommandList *pCommandList);

    /// <summary>
    /// まとめてスキニングする3段目（加速構造へ反映し UAV から頂点バッファへ遷移）
    /// </summary>
    /// <param name="outBarriers">遷移の追加先</param>
    void AppendSkinningEndBarrier(std::vector<D3D12_RESOURCE_BARRIER> &outBarriers);

    /// <summary>
    /// 描画
    /// </summary>
    /// <param name="materials">マテリアル配列</param>
    /// <param name="color">色配列</param>
    /// <param name="lighting">ライティング有効フラグ</param>
    /// <param name="reflect">反射有効フラグ</param>
    /// <param name="instanceCount">インスタンス数（1より大きいとインスタンシング描画）</param>
    void Draw(const std::vector<std::unique_ptr<Material>> &materials, std::vector<ObjColor> &color, bool lighting, bool reflect, uint32_t instanceCount = 1);

    /// <summary>
    /// シャドウパス描画（深度のみ）
    /// </summary>
    /// <param name="instanceCount">インスタンス数（1より大きいとインスタンシング描画）</param>
    void DrawShadow(uint32_t instanceCount = 1);

    /// <summary>
    /// Getter
    /// </summary>
    const ModelData &GetModelData() const { return sharedSource_ ? sharedSource_->data : modelData_; }
    const ModelData &GetSharedModelData() const { return GetModelData(); }
    bool IsGltf() { return isGltf_; }
    bool IsLoadFailed() const { return GetModelData().loadFailed; }
    const AABB &GetLocalBounds() const { return localBounds_; }
    size_t GetMeshCount() const { return meshes_.size(); }
    Mesh *GetMesh(uint32_t index) { return (index < meshes_.size()) ? meshes_[index].get() : nullptr; }
    Animator *GetAnimator() { return pAnimator_; }
    Skin *GetSkin() const { return pSkin_; }

    /// <summary>
    /// スキニングで動くモデルか（gltf・アニメーション・ボーンが揃っているか）
    /// </summary>
    bool IsSkinned() const
    {
        return isGltf_ && pAnimator_ && GetModelData().hasAnimations && GetModelData().hasBones;
    }

    /// <summary>
    /// Setter
    /// </summary>
    void SetSrv(SrvManager *pSrvManager) { pSrvManager_ = pSrvManager; }
    void SetAnimator(Animator *pAnimator)
    {
        pAnimator_ = pAnimator;
        pAnimator_->SetModelData(GetModelData());
    }
    void SetSkin(Skin *skin) { pSkin_ = skin; }
    void SetBone(Bone *bone) { pBone_ = bone; }

  private:
    /// <summary>
    /// 同じファイルから読み込んだ体同士で共有する読み込み結果と GPU バッファ
    /// </summary>
    struct SharedSource
    {
        std::filesystem::file_time_type writeTime{}; // 読み込み時のファイルの更新時刻
        ModelData data;                              // 解析結果
        std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> vertexBuffers; // メッシュごとの頂点バッファ
        std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>> indexBuffers;  // メッシュごとのインデックスバッファ
    };

    /// <summary>
    /// ファイルのパスごとの共有の読み込み結果
    /// </summary>
    static std::unordered_map<std::string, std::weak_ptr<SharedSource>> &SharedSources();

    /// <summary>
    /// 使える共有の読み込み結果を検索（ファイル更新後の物は対象外）
    /// </summary>
    /// <param name="filePath">モデルファイルのパス</param>
    /// <returns>std::shared_ptr&lt;SharedSource&gt;: 無ければ nullptr</returns>
    static std::shared_ptr<SharedSource> FindSharedSource(const std::string &filePath);

    /// <summary>
    /// ノード読み取り
    /// </summary>
    /// <param name="node">Assimpノード</param>
    /// <returns>Node: 変換したノードデータ</returns>
    static Node ReadNode(aiNode *node);

    /// <summary>
    /// 全メッシュの頂点からローカル空間の境界ボックスを算出（頂点が無ければ単位サイズ）
    /// </summary>
    void CalcLocalBounds();

  private:
    std::shared_ptr<SharedSource> sharedSource_; // 共有中の読み込み結果（最後の体の破棄で解放）

    ModelCommon *pModelCommon_;  // モデル共通クラス
    SrvManager *pSrvManager_;    // SRVマネージャー
    ModelData modelData_;        // 共有しないモデルのデータ（共有時は空）
    std::string filename_;       // ファイル名
    std::string directorypath_;  // ディレクトリパス
    bool isGltf_ = false;        // GLTFフォーマットフラグ
    Matrix4x4 localMatrix_;      // ローカル行列

    AABB localBounds_ = {{-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}}; // ローカル空間の境界ボックス

    std::vector<std::unique_ptr<Mesh>> meshes_; // メッシュ配列

    Animator *pAnimator_ = nullptr; // アニメーター
    Skin *pSkin_ = nullptr;         // スキン
    Bone *pBone_ = nullptr;         // ボーン

    bool skinOutputInVertexState_ = false; // スキンの出力バッファが頂点バッファの状態か
};
} // namespace Hagine
