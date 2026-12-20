#pragma once
#include "camera/projection/ViewProjection.h"
#include "object/Object3d.h"
#include "type/Matrix4x4.h"
#include "type/Vector4.h"
#include <cstdint>
#include <d3d12.h>
#include <resource/FrameUploadBuffer.h>
#include <unordered_map>
#include <vector>
#include <wrl.h>

namespace Hagine {
class DirectXCommon;
class WorldTransform;

/// <summary>
/// GPU へ送るインスタンス1個分のデータ（Object3dInstanced.VS.hlsl / ShadowMapInstanced.VS.hlsl の ObjectInstanceData と同じ並び）
/// </summary>
struct ObjectInstanceData
{
    Matrix4x4 wvp;                   // ワールドビュープロジェクション行列
    Matrix4x4 world;                 // ワールド行列
    Matrix4x4 worldInverseTranspose; // ワールド逆転置行列（法線用）
    Matrix4x4 lightWVP;              // ライト空間のWVP行列（シャドウ用）
    Vector4 color;                   // 個体ごとの色（マテリアル色に乗算）
};
static_assert(sizeof(ObjectInstanceData) == 272, "ObjectInstanceData は272B。HLSL の ObjectInstanceData と一致させること");

/// <summary>
/// 同じモデルを参照するオブジェクトを1回の描画にまとめるインスタンシング描画のバッチャ（Begin〜Flush の間の BaseObject::Draw が対象）
/// </summary>
class Object3dInstancing
{
  private:
    Object3dInstancing() = default;
    ~Object3dInstancing() = default;
    Object3dInstancing(Object3dInstancing &) = delete;
    Object3dInstancing &operator=(Object3dInstancing &) = delete;

  public:
    /// <summary>
    /// インスタンスの取得
    /// </summary>
    static Object3dInstancing *GetInstance()
    {
        static Object3dInstancing instance;
        return &instance;
    }

    /// <summary>
    /// 終了処理
    /// </summary>
    void Finalize();

    /// <summary>
    /// フレーム先頭の処理（インスタンスバッファの書き込み位置を先頭へ戻す）
    /// </summary>
    void BeginFrame();

    /// <summary>
    /// 収集の開始（このパスのバッチをリセット）
    /// </summary>
    void Begin();

    /// <summary>
    /// 描画対象をバッチへ追加（追加できない場合は呼び出し側で通常描画）
    /// </summary>
    /// <param name="pObject3d">対象の Object3d</param>
    /// <param name="worldTransform">ワールド変換（描画用オフセット適用後の値）</param>
    /// <param name="viewProjection">ビュープロジェクション</param>
    /// <param name="reflect">反射有効フラグ</param>
    /// <param name="lighting">ライティング有効フラグ</param>
    /// <returns>追加できたら true</returns>
    bool TrySubmit(Object3d *pObject3d, const WorldTransform &worldTransform,
                   const ViewProjection &viewProjection, bool reflect, bool lighting);

    /// <summary>
    /// 追加したバッチをまとめて描画
    /// </summary>
    /// <param name="viewProjection">ビュープロジェクション</param>
    void Flush(const ViewProjection &viewProjection);

    /// <summary>
    /// インスタンシングの有効・無効を設定（無効時は全て1体ずつ描画）
    /// </summary>
    void SetEnabled(bool enabled) { enabled_ = enabled; }

    /// <summary>
    /// インスタンシングが有効か取得
    /// </summary>
    bool IsEnabled() const { return enabled_; }

    /// <summary>
    /// 収集中か取得
    /// </summary>
    bool IsCollecting() const { return collecting_; }

    /// <summary>
    /// 直近フレームのまとめて描いたバッチ数を取得
    /// </summary>
    uint32_t GetLastBatchCount() const { return lastBatchCount_; }

    /// <summary>
    /// 直近フレームのまとめて描いたインスタンス総数を取得
    /// </summary>
    uint32_t GetLastInstanceCount() const { return lastInstanceCount_; }

    /// <summary>
    /// 直近フレームの減らせた描画コール数を取得
    /// </summary>
    uint32_t GetLastMergedDrawCount() const { return lastMergedDrawCount_; }

  private:
    /// <summary>
    /// 同じ描画設定でまとめられるオブジェクト群
    /// </summary>
    struct Batch
    {
        Object3d *pRepresentative = nullptr;       // バインドに使う代表オブジェクト
        bool reflect = false;                      // 反射有効フラグ
        bool lighting = true;                      // ライティング有効フラグ
        std::vector<ObjectInstanceData> instances; // インスタンスのデータ
    };

    /// <summary>
    /// インスタンスバッファを必要な要素数まで確保し直す（永続マップ）
    /// </summary>
    /// <param name="requiredCount">必要な要素数</param>
    void EnsureInstanceBuffer(size_t requiredCount);

  private:
    DirectXCommon *pDxCommon_ = nullptr; // DirectX の共通処理

    std::unordered_map<size_t, Batch> batches_; // パスごとのバッチ（キーは Object3d::ComputeBatchSignature の値）
    bool collecting_ = false;                   // 収集中か
    bool enabled_ = true;                       // インスタンシングの有効フラグ

    FrameUploadBuffer instanceResource_;                        // 全バッチのインスタンスを連結して置くアップロードバッファ
    ObjectInstanceData *pInstanceData_ = nullptr;               // インスタンスバッファの書き込み先
    size_t instanceCapacity_ = 0;                               // インスタンスバッファの要素数
    size_t writeCursor_ = 0;                                    // このフレームの書き込み位置（パスをまたいで前進）
    std::vector<FrameUploadBuffer> retiredInstanceResources_;   // 確保し直した古いバッファ（GPU が参照中の可能性あり）

    uint32_t lastBatchCount_ = 0;      // まとめて描いたバッチ数
    uint32_t lastInstanceCount_ = 0;   // まとめて描いたインスタンス総数
    uint32_t lastMergedDrawCount_ = 0; // 減らせた描画コール数（インスタンス総数 - バッチ数）
};

/// <summary>
/// スコープ内の BaseObject::Draw をまとめて描画するための収集範囲（収集中の場合は外側の収集へ合流）
/// </summary>
class Object3dInstancingScope
{
  public:
    /// <summary>
    /// 収集の開始
    /// </summary>
    /// <param name="viewProjection">ビュープロジェクション</param>
    explicit Object3dInstancingScope(const ViewProjection &viewProjection)
        : viewProjection_(viewProjection), isOwner_(!Object3dInstancing::GetInstance()->IsCollecting())
    {
        if (isOwner_)
        {
            Object3dInstancing::GetInstance()->Begin();
        }
    }

    /// <summary>
    /// 収集した分の描画
    /// </summary>
    ~Object3dInstancingScope()
    {
        if (isOwner_)
        {
            Object3dInstancing::GetInstance()->Flush(viewProjection_);
        }
    }

    Object3dInstancingScope(const Object3dInstancingScope &) = delete;
    Object3dInstancingScope &operator=(const Object3dInstancingScope &) = delete;

  private:
    const ViewProjection &viewProjection_; // ビュープロジェクション
    bool isOwner_ = false;                 // 収集を開始した側か
};
} // namespace Hagine
