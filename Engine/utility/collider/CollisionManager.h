#pragma once
#define NOMINMAX
#include "ColliderBase.h"
#include "type/AABBCollider.h"
#include "type/CylinderCollider.h"
#include "type/MeshCollider.h"
#include "type/OBBCollider.h"
#include "type/SphereCollider.h"
#include <camera/projection/ViewProjection.h>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

struct ImDrawList;
struct ImVec2;

namespace Hagine {

/// <summary>
/// レイキャストが当たった1点の情報
/// </summary>
struct RaycastHit
{
    ColliderBase *pCollider = nullptr; // 当たったコライダー
    Vector3 position{};                // 当たった点（ワールド空間）
    Vector3 normal{};                  // 当たった面の法線（レイ側・ワールド空間）
    float distance = 0.0f;             // 始点からの距離
};

/// <summary>
/// 接触点1つ分の位置とめり込み量
/// </summary>
struct ContactPoint
{
    Vector3 position{};   // 接触点（ワールド空間）
    float depth = 0.0f;   // 法線方向のめり込み量
    uint32_t feature = 0; // 接触の特徴番号（フレーム間の対応付け用）
};

/// <summary>
/// 2コライダー間の接触法線と接触点群
/// </summary>
struct ContactManifold
{
    static constexpr int kMaxPoints = 8;

    Vector3 normal{};                  // a を b から押し出す向きの単位法線
    float depth = 0.0f;                // 最大めり込み量
    ContactPoint points[kMaxPoints]{}; // 接触点
    int pointCount = 0;                // 有効な接触点の数
};

/// <summary>
/// 全コライダーの登録・更新・タグとマスクによる衝突判定を行うシングルトン
/// </summary>
class CollisionManager
{
  public:
    /// ===================================================
    /// public method
    /// ===================================================

    /// <summary>
    /// インスタンスを取得
    /// </summary>
    /// <returns>CollisionManager*: シングルトンインスタンス</returns>
    static CollisionManager *GetInstance()
    {
        static CollisionManager instance;
        return &instance;
    }

    /// <summary>
    /// コライダーを登録
    /// </summary>
    /// <param name="pCollider">登録するコライダー</param>
    void Register(ColliderBase *pCollider);

    /// <summary>
    /// コライダーの登録を解除
    /// </summary>
    /// <param name="pCollider">解除するコライダー</param>
    void Unregister(ColliderBase *pCollider);

    /// <summary>
    /// 登録済みコライダーを全てクリア
    /// </summary>
    void Clear();

    /// <summary>
    /// コライダーのタグ変更に追従してグループを更新
    /// </summary>
    /// <param name="pCollider">対象のコライダー</param>
    /// <param name="oldTag">変更前のタグ</param>
    /// <param name="newTag">変更後のタグ</param>
    void UpdateColliderTag(ColliderBase *pCollider, const std::string &oldTag, const std::string &newTag);

    /// <summary>
    /// 更新処理（ワールド変換更新と衝突判定）
    /// </summary>
    void Update();

    /// <summary>
    /// 停止中の更新（ワールド変換と当たっている表示のみ、押し出し・コールバックなし）
    /// </summary>
    void UpdateWhileStopped();

    /// <summary>
    /// 全コライダーのデバッグ描画
    /// </summary>
    /// <param name="viewProjection">ビュープロジェクション</param>
    void DebugDraw(const ViewProjection &viewProjection);

    /// <summary>
    /// 登録済みコライダーへのレイ判定（一番手前の当たりを取得、無効なコライダーは除外）
    /// </summary>
    /// <param name="origin">レイの始点（ワールド空間）</param>
    /// <param name="direction">レイの方向（正規化不要）</param>
    /// <param name="maxDistance">判定する最大距離</param>
    /// <param name="tagFilter">対象にするタグ（空なら全タグ）</param>
    /// <param name="outHit">当たった点の情報</param>
    /// <param name="ignoreOwnerName">無視する持ち主のオブジェクト名（空なら無視しない）</param>
    /// <param name="pIgnore">無視するコライダー1つ（不要なら nullptr）</param>
    /// <returns>bool: 当たったら true</returns>
    bool RaycastClosest(const Vector3 &origin, const Vector3 &direction, float maxDistance,
                        const std::vector<std::string> &tagFilter, RaycastHit &outHit,
                        const std::string &ignoreOwnerName = {}, const ColliderBase *pIgnore = nullptr) const;

    /// <summary>
    /// 2つのコライダーの重なりを判定（衝突の記録とコールバックは変えない）
    /// </summary>
    /// <param name="a">コライダーA</param>
    /// <param name="b">コライダーB</param>
    /// <returns>bool: 重なっていれば true</returns>
    bool TestOverlap(ColliderBase *a, ColliderBase *b) { return TestCollision(a, b); }

    /// <summary>
    /// 指定タグの登録済みコライダーを取得
    /// </summary>
    /// <param name="tag">タグ名</param>
    /// <returns>const std::vector&lt;ColliderBase*&gt;&: コライダーの一覧（無ければ空）</returns>
    const std::vector<ColliderBase *> &GetCollidersWithTag(const std::string &tag) const
    {
        static const std::vector<ColliderBase *> kEmpty;
        const auto it = collidersByTag_.find(tag);
        return it != collidersByTag_.end() ? it->second : kEmpty;
    }

    /// <summary>
    /// OBB同士のめり込み解消ベクトル（MTV）を計算
    /// </summary>
    /// <param name="a">OBBコライダーA</param>
    /// <param name="b">OBBコライダーB</param>
    /// <param name="outMTV">出力されるめり込み解消ベクトル</param>
    /// <returns>bool: めり込みがあれば true</returns>
    bool CalculateDepenetration(OBBCollider *a, OBBCollider *b, Vector3 &outMTV);

    /// <summary>
    /// AABB同士のめり込み解消ベクトル（MTV）を計算
    /// </summary>
    /// <param name="a">AABBコライダーA</param>
    /// <param name="b">AABBコライダーB</param>
    /// <param name="outMTV">出力されるめり込み解消ベクトル</param>
    /// <returns>bool: めり込みがあれば true</returns>
    bool CalculateDepenetration(AABBCollider *a, AABBCollider *b, Vector3 &outMTV);

    /// <summary>
    /// 任意の2コライダーのめり込み解消ベクトル（MTV）を計算（全形状の組み合わせ）
    /// </summary>
    /// <param name="a">押し出される側のコライダー</param>
    /// <param name="b">押し出す基準となるコライダー</param>
    /// <param name="outMTV">a に加算するとめり込みが解消される MTV</param>
    /// <returns>bool: めり込みがあれば true</returns>
    bool ComputeDepenetration(ColliderBase *a, ColliderBase *b, Vector3 &outMTV);

    /// <summary>
    /// a を b から押し出す法線と、a 側の接触点群を求める
    /// </summary>
    /// <param name="a">押し出される側のコライダー</param>
    /// <param name="b">押し出す基準となるコライダー</param>
    /// <param name="outManifold">接触情報</param>
    /// <returns>bool: めり込みがあれば true</returns>
    bool ComputeContactManifold(ColliderBase *a, ColliderBase *b, ContactManifold &outManifold);

    /// <summary>
    /// OBBと円柱の衝突判定
    /// </summary>
    /// <param name="obb">OBBコライダー</param>
    /// <param name="cylinder">円柱コライダー</param>
    /// <returns>bool: 衝突していれば true</returns>
    bool IsCollisionOBBCylinder(OBBCollider *obb, CylinderCollider *cylinder);

    /// <summary>
    /// OBBと円柱のめり込み解消ベクトル（MTV）を計算
    /// </summary>
    /// <param name="obb">OBBコライダー</param>
    /// <param name="cylinder">円柱コライダー</param>
    /// <param name="outMTV">出力されるめり込み解消ベクトル</param>
    /// <returns>bool: めり込みがあれば true</returns>
    bool CalculateDepenetrationOBBCylinder(OBBCollider *obb, CylinderCollider *cylinder, Vector3 &outMTV);

#ifdef USE_IMGUI
    /// <summary>
    /// タグの追加・削除UI（タグ管理タブ）
    /// </summary>
    void ImGuiTagManager()
    {
        ColliderTagManager::GetInstance()->ImGuiTagManager();
    }

    /// <summary>
    /// コライダー窓（一覧・追加・詳細の編集）を描画
    /// </summary>
    void ImGuiColliderInspector();

    /// <summary>
    /// コライダー1つの詳細の編集UIを描画（コライダー窓とインスペクタで共通）
    /// </summary>
    /// <param name="pCollider">編集するコライダー</param>
    void DrawColliderEditor(ColliderBase *pCollider);

    /// <summary>
    /// コライダー窓を開いて指定のコライダーを選択
    /// </summary>
    /// <param name="pCollider">選択するコライダー</param>
    void OpenInEditor(ColliderBase *pCollider);

    /// <summary>
    /// OpenInEditor の依頼を取得（依頼があれば true）
    /// </summary>
    bool ConsumeEditorOpenRequest();

    /// <summary>
    /// エディタからの削除などの依頼を処理（フレームの頭で毎フレーム呼ぶ）
    /// </summary>
    void ProcessEditorRequests();

    /// <summary>
    /// 指定のコライダーと当たっている相手の一覧を取得
    /// </summary>
    /// <param name="pCollider">対象のコライダー</param>
    std::vector<ColliderBase *> GetCollidingPartners(const ColliderBase *pCollider) const;

    /// <summary>
    /// 窓を開かずに指定のコライダーを選択
    /// </summary>
    /// <param name="pCollider">選択するコライダー</param>
    void SelectInEditor(ColliderBase *pCollider)
    {
        pInspectorSelected_ = pCollider;
        MarkEditorShown();
    }

    /// <summary>
    /// 選択中のコライダーをシーン窓の上に重ねて描画（シーン窓の描画中に呼ぶ）
    /// </summary>
    /// <param name="pDrawList">シーン窓の描画リスト</param>
    /// <param name="viewProjection">シーンのカメラ</param>
    /// <param name="sceneMin">シーンの絵の左上（画面座標）</param>
    /// <param name="sceneSize">シーンの絵の大きさ</param>
    void DrawSelectedOverlay(ImDrawList *pDrawList, const ViewProjection &viewProjection, const ImVec2 &sceneMin, const ImVec2 &sceneSize);

    /// <summary>
    /// 全体の表示スイッチを取得（「デバッグ線」窓と結び付け）
    /// </summary>
    bool *GetVisibleFlag() { return &isVisible_; }

    /// <summary>
    /// このフレームにコライダーの詳細を表示したことを記録
    /// </summary>
    void MarkEditorShown();
#endif

    /// <summary>
    /// タグ名から決まる色を取得（同じタグは同じ色）
    /// </summary>
    /// <param name="tag">タグ名</param>
    static Vector4 TagColor(const std::string &tag);

  private:
    /// ===================================================
    /// private method
    /// ===================================================

    /// <summary>
    /// コンストラクタ
    /// </summary>
    CollisionManager() = default;

    /// <summary>
    /// デストラクタ
    /// </summary>
    ~CollisionManager() = default;
    CollisionManager(const CollisionManager &) = delete;
    CollisionManager &operator=(const CollisionManager &) = delete;

    /// <summary>
    /// 全コライダーのワールド変換を更新
    /// </summary>
    void UpdateColliders();

    /// <summary>
    /// 1つのコライダーに対するレイ判定（形状ごとの計算へ振り分け）
    /// </summary>
    /// <param name="pCollider">対象のコライダー</param>
    /// <param name="origin">レイの始点</param>
    /// <param name="direction">レイの方向（正規化済み）</param>
    /// <param name="maxDistance">判定する最大距離</param>
    /// <param name="outDistance">始点からの距離</param>
    /// <param name="outNormal">当たった面の法線</param>
    /// <returns>bool: 当たったら true</returns>
    static bool RaycastCollider(const ColliderBase *pCollider, const Vector3 &origin, const Vector3 &direction,
                                float maxDistance, float &outDistance, Vector3 &outNormal);

    /// <summary>
    /// 衝突対象となるペアを総当たりで判定
    /// </summary>
    /// <param name="fireCallbacks">false なら当たっている表示のみ</param>
    void CheckCollisions(bool fireCallbacks);

    /// <summary>
    /// コライダーペアの衝突状態を判定しコールバックを発火
    /// </summary>
    /// <param name="a">コライダーA</param>
    /// <param name="b">コライダーB</param>
    /// <param name="fireCallbacks">false なら当たっている表示のみ（衝突状態も更新しない）</param>
    void CheckCollisionPair(ColliderBase *a, ColliderBase *b, bool fireCallbacks);

    /// <summary>
    /// 2つのコライダーの形状に応じた衝突判定を実行
    /// </summary>
    /// <param name="a">コライダーA</param>
    /// <param name="b">コライダーB</param>
    /// <returns>bool: 衝突していれば true</returns>
    bool TestCollision(ColliderBase *a, ColliderBase *b);

    // 形状ごとの衝突判定
    bool IsCollision(const Sphere &s1, const Sphere &s2);
    bool IsCollision(const AABB &aabb1, const AABB &aabb2);
    bool IsCollision(const OBB &obb1, const OBB &obb2);
    bool IsCollision(const AABB &aabb, const Sphere &sphere);
    bool IsCollision(const OBB &obb, const Sphere &sphere);
    bool IsCollision(const AABB &aabb, const OBB &obb);

    // 分離軸判定の補助
    void ProjectOBB(const OBB &obb, const Vector3 &axis, float &min, float &max);
    void ProjectAABB(const Vector3 &axis, const AABB &aabb, float &outMin, float &outMax);
    bool TestAxis(const Vector3 &axis, const OBB &obb1, const OBB &obb2);
    bool TestAxis(const Vector3 &axis, const AABB &aabb, const OBB &obb);

    /// ===================================================
    /// private variables
    /// ===================================================

    std::unordered_map<std::string, std::vector<ColliderBase *>> collidersByTag_; // タグごとのコライダー

    /// <summary>
    /// 衝突状態を管理するコライダーの組
    /// </summary>
    struct CollisionPair
    {
        ColliderBase *a;
        ColliderBase *b;

        bool operator==(const CollisionPair &other) const
        {
            return (a == other.a && b == other.b) || (a == other.b && b == other.a);
        }
    };

    /// <summary>
    /// コライダーペアのハッシュ関数（順序非依存）
    /// </summary>
    struct CollisionPairHash
    {
        std::size_t operator()(const CollisionPair &pair) const
        {
            auto ptrA = reinterpret_cast<std::uintptr_t>(pair.a);
            auto ptrB = reinterpret_cast<std::uintptr_t>(pair.b);
            return std::hash<std::uintptr_t>{}((std::min)(ptrA, ptrB)) ^
                   (std::hash<std::uintptr_t>{}((std::max)(ptrA, ptrB)) << 1);
        }
    };

    std::unordered_map<CollisionPair, bool, CollisionPairHash> collisionStates_; // ペアごとの衝突状態

    bool isVisible_ = false;                        // 全体のデバッグ表示フラグ
    Vector4 hitColor_ = {1.0f, 0.25f, 0.25f, 1.0f}; // 当たっている間の線の色

#ifdef USE_IMGUI
    ColliderBase *pInspectorSelected_ = nullptr;          // インスペクタで選択中のコライダー
    std::string inspectorSearch_;                         // 一覧の絞り込み（名前・タグ）
    int inspectorTypeFilter_ = -1;                        // 種類の絞り込み（-1 = すべて / ColliderType）
    bool inspectorEnabledOnly_ = false;                   // 当たり判定が有効な物だけ表示するか
    bool highlightSelected_ = true;                       // 選んだコライダーをシーンで点滅させるか
    bool highlightXRay_ = true;                           // 点滅をシーン窓の上にも重ねて描くか
    bool colorByTag_ = false;                             // タグの色で塗り分けるか
    Vector4 highlightColor_ = {1.0f, 0.82f, 0.15f, 1.0f}; // 選んだコライダーの点滅の色
    int editorShownFrame_ = -100;                         // コライダーの詳細を最後に表示したフレーム

    /// <summary>
    /// コライダーが登録済みかを判定（ポインタの比較のみ）
    /// </summary>
    /// <param name="pCollider">対象のコライダー</param>
    bool IsRegistered(const ColliderBase *pCollider) const;

    /// <summary>
    /// タグの色で塗り分けるかを設定（設定の色は変更しない）
    /// </summary>
    /// <param name="enable">塗り分けるか</param>
    void SetColorByTag(bool enable) { colorByTag_ = enable; }

    /// <summary>
    /// 強調表示するコライダーを取得（無ければ nullptr）
    /// </summary>
    ColliderBase *GetHighlightedCollider() const;

    /// <summary>
    /// シーンの選択に合わせて一覧のコライダーを選択
    /// </summary>
    void FollowSceneSelection();

    /// <summary>
    /// 「＋追加」のポップアップ（付ける物と形の選択）を描画
    /// </summary>
    void DrawAddColliderPopup();

    bool inspectorGroupByOwner_ = true;      // 一覧を持ち主ごとにまとめる（false ならタグごと）
    bool inspectorSelectedOnly_ = false;     // シーンで選んでいる物のコライダーだけ出す
    bool inspectorFollowSelection_ = true;   // シーンで選んだ物のコライダーを一覧でも選ぶ
    std::string lastSceneSelection_;         // 前のフレームにシーンで選んでいた物
    std::string addOwnerName_;               // 「＋追加」で付ける先
    std::string addOwnerFilter_;             // 付ける先を選ぶときの絞り込み
    ColliderBase *pPendingDelete_ = nullptr; // 次のフレームの頭で消すコライダー
    bool openEditorRequested_ = false;       // コライダー窓を開く依頼
#endif
};
} // namespace Hagine
