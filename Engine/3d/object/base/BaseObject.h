#pragma once
#include "Easing.h"
#include "animation/ik/FootIkSolver.h"
#include "animation/ik/HandIkSolver.h"
#include "animation/ik/LookAtSolver.h"
#include "animation/ik/SpringBoneSolver.h"
#include "animation/state/AnimationStateMachineRunner.h"
#include "camera/projection/ViewProjection.h"
#include "collider/ColliderBase.h"
#include "collider/type/AABBCollider.h"
#include "collider/type/CylinderCollider.h"
#include "collider/type/MeshCollider.h"
#include "collider/type/OBBCollider.h"
#include "collider/type/SphereCollider.h"
#include "data/DataHandler.h"
#include "nlohmann/json.hpp"
#include "object/Object3d.h"
#include "transform/ObjColor.h"
#include "transform/WorldTransform.h"
#include <graphics/pipeline/PipelineManager.h>
#include <optional>
#include <string>

namespace Hagine {
class SkyBox;
class MetaBallSource;
class BaseObject {
    friend class PhysicsWorld;

  public:
    /// ===================================================
    /// public variables
    /// ===================================================

    std::unique_ptr<DataHandler> objectData_{};
    std::unique_ptr<DataHandler> AnimaDatas_{};
    BaseObject();
    virtual ~BaseObject();

  protected:
    /// ===================================================
    /// protected variables
    /// ===================================================

    // モデル配列データ
    std::unique_ptr<Object3d> obj3d_{};
    // ベースのワールド変換データ
    std::unique_ptr<WorldTransform> transform_{};

    Quaternion q_{};
    // ライティング
    bool isLighting_ = true;
    bool cameraFadeEnabled_ = true; // カメラに近いと透ける（CameraFade）
    std::vector<std::string> hiddenCameras_{}; // 映さないカメラ
    // isLoop_ は後方互換のために残しているが、ループ制御は
    // AddAnimation(path, loop) で登録したアニメーションごとのフラグが優先される
    bool skeletonDraw_ = false;
    bool isModelDraw_ = true;
    bool isWireframe_ = false;
    bool reflect_ = false;
    bool isPrimitive_ = false;
    bool isRainbow_ = false;
    bool isAlive_ = true;
    // モデル生成時に jsons/ObjectDatas/名前.json（オブジェクト単体の保存）を読むか。
    // コードで作るゲーム側のオブジェクトはこれで調整値を引き継ぐ。
    // エディタで置く物の中身はシーンファイルが持つので、BaseObjectManager が false にする
    bool loadObjectDataFile_ = true;

    std::string objectName_{};
    // 保存・読み込みのファイル名に使う名前（Init に渡された、連番を付ける前の名前）。
    // 同じ名前で何体作っても（enemy, enemy_0, enemy_1 …）同じ調整値を読み書きする
    std::string dataName_{};
    std::string modelPath_{};
    std::vector<std::string> texturePaths_{};
    std::string texturePath_{};
    std::string normalMapPath_{}; // 法線マップ選択UIで選ばれた（適用前の）パス

    BaseObject *pParent_ = nullptr;
    std::list<BaseObject *> children_{};

    PrimitiveType type_ = PrimitiveType::Count;

  private:
    using json = nlohmann::json;

  public:
    /// ===================================================
    /// public method
    /// ===================================================

    // 初期化（名前が他と重なると "_0", "_1" … を付けて区別。実際の名前は GetName で取得）
    virtual void Init(const std::string &objectName);
    // 更新（エディタの一時停止・停止中は基底の BaseObject::Update のみ呼び出し。切り替えは UpdateHierarchy）
    virtual void Update();
    // 描画
    virtual void Draw(const ViewProjection &viewProjection);
    void UpdateWorldTransformHierarchy();
    void UpdateHierarchy();

    virtual void CreateModel(const std::string &modelname);
    virtual void CreatePrimitiveModel(const PrimitiveType &type);

    /// <summary>
    /// 位置・コライダー・物理などを残したまま、見た目を指定モデルへ差し替え（追加済みのアニメーションは解除）
    /// </summary>
    /// <param name="modelPath">models ルートからの相対パス</param>
    /// <returns>bool: 差し替えた、または既に同じモデルなら true（ファイルが無ければ false で今のまま）</returns>
    bool ChangeModel(const std::string &modelPath);

    /// <summary>
    /// メタボールとして生成（自分のモデルは描かず、同じグループのメタボールと融合した表面として描画）
    /// </summary>
    /// <param name="groupName">融合するグループ名（空なら名前なしの物すべてと融合）</param>
    void CreateMetaBallModel(const std::string &groupName = "");

    /// <summary>
    /// モデルのファイルを読み直す（位置・色・テクスチャ・コライダーは維持、メッシュコライダーと IK・揺れ物の骨は再取得）
    /// </summary>
    /// <returns>bool: 読み直せたら true</returns>
    bool ReloadModel();

    /// <summary>
    /// アニメーションを追加登録
    /// </summary>
    /// <param name="filePath">アニメーションファイルパス</param>
    /// <param name="loop">ループ再生するか（既定 true、攻撃系は false）</param>
    void AddAnimation(const std::string &filePath, bool loop = true) {
        if (obj3d_) {
            obj3d_->AddAnimation(filePath, loop);
        }
    }

    /// <summary>
    /// ローカル軸まわりに指定角度（度）だけ回転
    /// </summary>
    void RotateDegrees(const Vector3 &degrees) {
        if (!transform_) {
            return;
        }
        transform_->SetRotationQuaternion(transform_->GetRotationQuaternion() * Quaternion::FromEulerDegrees(degrees));
    }

    virtual void DrawImGui();

    /// <summary>
    /// 派生クラス独自のインスペクタ項目を描画（DebugObject から呼び出し、DrawImGui の override より優先）
    /// </summary>
    virtual void DrawImGuiExtension() {}

    /// <summary>
    /// 独自項目を出すタブの名前（nullptr ならタブなし、DrawImGuiExtension を実装したクラスは返す）
    /// </summary>
    /// <returns>const char*: タブ名（不要なら nullptr）</returns>
    virtual const char *GetImGuiExtensionName() const { return nullptr; }

    /// <summary>
    /// インスペクタの「見た目」タブにマテリアル欄を出すか（メタボールは非表示）
    /// </summary>
    virtual bool HasInspectorMaterial() const { return metaBall_ == nullptr; }

    /// <summary>
    /// レイトレーシングの加速構造へ積むか（既定はモデル描画中またはメタボール）
    /// </summary>
    virtual bool IsRaytracingVisible() const { return isModelDraw_ || metaBall_ != nullptr; }

    /// <summary>
    /// 複製元の設定をこのオブジェクトへ反映（派生クラスは基底を呼んでから独自データを追加）
    /// </summary>
    /// <param name="source">複製元</param>
    virtual void CopyPropertiesFrom(const BaseObject &source);

    /// <summary>
    /// 名前を付け替え、コライダー・子・ステートマシン側の名前も更新（BaseObjectManager::RenameObject から呼び出し）
    /// </summary>
    /// <param name="newName">新しい名前（一意であること）</param>
    void ApplyRename(const std::string &newName);

    SphereCollider *AddSphereCollider(const std::string &name = "");
    AABBCollider *AddAABBCollider(const std::string &name = "");
    OBBCollider *AddOBBCollider(const std::string &name = "");
    CylinderCollider *AddCylinderCollider(const std::string &name = "");
    // 自身のモデル形状から三角形メッシュコライダーを生成（静的な複雑形状向け）
    MeshCollider *AddMeshCollider(const std::string &name = "");

    /// <summary>
    /// エディタで選んだ形のコライダーを追加（保存済みの設定が無ければタグ・当たる相手・大きさに既定値）
    /// </summary>
    /// <param name="type">形</param>
    /// <returns>ColliderBase*: 足したコライダー</returns>
    ColliderBase *AddColliderForEditor(ColliderType type);

    /// <summary>
    /// コライダーを外して破棄（持っていなければ何もしない）
    /// </summary>
    /// <returns>bool: 外したら true</returns>
    bool RemoveCollider(const ColliderBase *pCollider);

    /// =================================================
    /// 親子付け
    /// =================================================

    void SetParent(BaseObject *parent);

    void AddChild(BaseObject *pChild);

    void DetachParent();

    void DetachChild(BaseObject *pChild);

    BaseObject *GetParent();

    std::list<BaseObject *> *GetChildren();

    BaseObject *GetChildByName(const std::string &name);

    /// ===================================================
    /// セーブロード
    /// ===================================================

    /// <summary>
    /// シーンファイルへ書く、このオブジェクト1体ぶんの状態（トランスフォーム・見た目・
    /// マテリアル・物理・コライダー・IK など）を JSON にまとめる。
    /// 作り直しに使うキー（modelPath / isPrimitive / primitiveType）は
    /// BaseObjectManager::CreateObjectFromState と同じなので、そのまま渡せる。
    /// 派生クラスが独自データ（メタボールの要素リストなど）を足すときは基底を呼んでから足すこと
    /// </summary>
    /// <returns>nlohmann::json: 1体ぶんの状態</returns>
    virtual nlohmann::json Serialize() const;

    /// <summary>
    /// Serialize の結果をこのオブジェクトへ戻す。モデルは作り済みであること
    /// （マテリアルやメッシュコライダーがモデルを前提にするため）。
    /// 親子付け（"parent"）は相手が揃ってから呼び出し側が行うので、ここでは扱わない。
    /// 書いていないキーは今の値のまま残る
    /// </summary>
    /// <param name="state">Serialize で得た状態</param>
    virtual void Deserialize(const nlohmann::json &state);

    // オブジェクト単体の保存（jsons/ObjectDatas/名前.json）。コードで作るオブジェクトの調整値用。
    // 派生クラスが独自データを足せるよう virtual にしてある。override する側は基底を必ず呼ぶこと
    virtual void SaveToJson();
    void LoadFromJson(const std::string &folderPath, const std::string &jsonName);
    /// <summary>
    /// 全コライダーを jsons/Collider/ 以下へ保存する。
    /// コライダー設定の保存場所はそこだけで、オブジェクトJSONには書かない
    /// </summary>
    void SaveColliders();

    /// <summary>
    /// jsons/Collider/ から、このオブジェクトのコライダーを読み込んで作り直す
    /// </summary>
    void LoadColliders();

    /// <summary>
    /// 持っているコライダーを JSON 配列へ写す（Undo・Play モード・シーンファイル共通）。
    /// SaveColliders と違いディスクへは書かない（毎フレーム呼ばれるため）
    /// </summary>
    /// <returns>nlohmann::json: コライダー1個を1要素とする配列</returns>
    nlohmann::json CaptureColliderState() const;

    /// <summary>
    /// CaptureColliderState で得た配列どおりにコライダーを揃え直す。
    /// 配列に無い物は消し、足りない物は作り、残った物は設定だけ戻す
    /// </summary>
    /// <param name="state">戻す状態</param>
    void RestoreColliderState(const nlohmann::json &state);

    /// <summary>
    /// コライダーの既定名を作る（&lt;オブジェクト名&gt;_&lt;種別&gt;Collider_&lt;連番&gt;）。
    /// 連番は今持っているコライダーと重ならない最小の値になる
    /// </summary>
    /// <param name="type">コライダーの形状種別</param>
    /// <returns>std::string: 既定名</returns>
    std::string MakeColliderName(ColliderType type) const;

    /// <summary>
    /// 保存済みJSONからコライダーを1つ作り、設定を反映して登録する
    /// </summary>
    /// <param name="colliderName">コライダー名（拡張子を除いたJSONのファイル名と同じ）</param>
    /// <param name="type">形状種別</param>
    /// <returns>ColliderBase*: 作成したコライダー（未知の種別なら nullptr）</returns>
    ColliderBase *AttachColliderFromJson(const std::string &colliderName, ColliderType type);

    /// <summary>
    /// 旧形式（オブジェクトJSONに埋め込んだ colliderCount / collider_N_*）を個別JSONへ移し替える。
    /// 一度変換すれば、以降は個別JSONだけが読まれる
    /// </summary>
    void MigrateLegacyColliders();

    /// <summary>
    /// コライダー生成直後に、保存フォルダ(jsons/Collider)へ保存済みの設定があれば読み込む。
    /// 無ければ何もしない（呼び出し側が設定した値のまま）。
    /// CollisionManager への登録より前に呼ぶことで、保存されたタグで正しく登録される
    /// </summary>
    /// <param name="collider">対象のコライダー</param>
    static void LoadColliderIfSaved(ColliderBase *collider);
    void SaveMaterials();
    void LoadMaterials();
    void AnimaSaveToJson();
    void AnimaLoadFromJson();
    void DebugCollider();
    void SaveParentChildRelationship();
    void LoadParentChildRelationship();

    /// =================================
    /// Getter
    /// =================================

    WorldTransform *GetWorldTransform() { return transform_.get(); }
    const WorldTransform &GetTransform() { return *transform_; }
    const Vector3 &GetLocalPosition() const { return transform_->translation_; }
    const Quaternion &GetLocalRotation() const { return transform_->quaternionRotation_; }
    const Vector3 &GetLocalScale() const { return transform_->scale_; }

    /// <summary>
    /// ローカル回転をオイラー角（度, XYZ）で取得
    /// </summary>
    Vector3 GetRotationDegrees() const { return transform_ ? transform_->GetRotationQuaternion().ToEulerDegrees() : Vector3{0.0f, 0.0f, 0.0f}; }

    Vector3 GetWorldPosition();
    Quaternion GetWorldRotation();
    Vector3 GetWorldScale();
    Matrix4x4 GetWorldMatrix() { return transform_ ? transform_->matWorld_ : MakeIdentity4x4(); }

    /// <summary>
    /// 描画専用オフセット込みのワールド行列を取得（transform_ は呼び出し前後で不変）
    /// </summary>
    /// <returns>Matrix4x4: 描画に使われるワールド行列</returns>
    Matrix4x4 GetRenderWorldMatrix();

    /// <summary>
    /// スキンモデルのジョイント（ボーン）のワールド座標を取得（描画オフセット込み）
    /// </summary>
    /// <param name="jointName">ジョイント名（例: "mixamorig:RightHand"）</param>
    /// <returns>std::optional&lt;Vector3&gt;: ワールド座標（ジョイントが無ければ nullopt）</returns>
    std::optional<Vector3> GetJointWorldPosition(const std::string &jointName);

    /// <summary>
    /// モデルのローカル空間AABBを取得（モデル未設定なら単位サイズのボックス）
    /// </summary>
    /// <returns>AABB: ローカル空間の境界ボックス</returns>
    AABB GetLocalBounds() const;

    std::string &GetName() { return objectName_; }
    const std::string &GetName() const { return objectName_; }
    // 保存・読み込みに使う名前（連番を付ける前の名前、重複が無ければ GetName と同じ）
    const std::string &GetDataName() const { return dataName_; }
    std::string GetParentName() const;
    std::vector<std::string> GetChildrenNames() const;

    /// <summary>
    /// 置いたときのプレハブ名（プレハブの根のみ保持、空ならプレハブと無関係）
    /// </summary>
    const std::string &GetPrefabSource() const { return prefabSource_; }

    Object3d *GetObject3d() { return obj3d_.get(); }
    std::string &GetModelPath() { return modelPath_; }
    PrimitiveType GetPrimitiveType() { return type_; }
    bool IsPrimitive() const { return isPrimitive_; }

    /// <summary>
    /// テクスチャパスを取得（範囲外の番号は配列を伸ばしてから返却）
    /// </summary>
    std::string &GetTexturePath(int index = 0) {
        if (index < 0) {
            index = 0;
        }
        if (texturePaths_.size() <= static_cast<size_t>(index)) {
            texturePaths_.resize(static_cast<size_t>(index) + 1);
        }
        return texturePaths_[index];
    }

    ModelAnimation *GetModelAnimation() { return obj3d_ ? obj3d_->GetCurrentModelAnimation() : nullptr; }
    bool AnimaIsFinish() { return obj3d_ ? obj3d_->IsFinish() : true; }

    /// <summary>
    /// メタボールとして生成されているか
    /// </summary>
    bool IsMetaBall() const { return metaBall_ != nullptr; }

    /// <summary>
    /// メタボールの要素・グループ（メタボールでなければ nullptr、使う側は metaball/MetaBallSource.h を include）
    /// </summary>
    MetaBallSource *GetMetaBall() { return metaBall_.get(); }
    const MetaBallSource *GetMetaBall() const { return metaBall_.get(); }

    const Vector4 GetColor(int index = 0) { return obj3d_ ? obj3d_->GetColor(index) : Vector4{1.0f, 1.0f, 1.0f, 1.0f}; }
    Material *GetMaterial(uint32_t index = 0) {
        return obj3d_ ? obj3d_->GetMaterial(index) : nullptr;
    }

    /// <summary>
    /// 指定テクスチャを使っているか（マテリアルとマテリアルグラフのテクスチャを確認）
    /// </summary>
    /// <param name="texturePath">テクスチャ名</param>
    bool UsesTexture(const std::string &texturePath) const;

    bool &GetIsModelDraw() { return isModelDraw_; }
    bool &GetLighting() { return isLighting_; }

    /// <summary>
    /// カメラに近いと透けるか
    /// </summary>
    bool GetCameraFadeEnabled() const { return cameraFadeEnabled_; }

    /// <summary>
    /// 指定カメラに映すか
    /// </summary>
    /// <param name="cameraName">カメラ名</param>
    bool IsVisibleInCamera(const std::string &cameraName) const;

    /// <summary>
    /// 映さないカメラの一覧
    /// </summary>
    const std::vector<std::string> &GetHiddenCameras() const { return hiddenCameras_; }

    /// <summary>
    /// 今描いているビューに映すか（カメラごとの設定と描画テクスチャの除外で判定）
    /// </summary>
    bool IsDrawnInCurrentView() const;

    bool GetShouldSave() const { return shouldSave_; }
    bool IsGizmoSelectable() const { return isGizmoSelectable_; }
    bool GetIsAlive() const { return isAlive_; }
    std::vector<std::unique_ptr<ColliderBase>> &GetColliders() { return colliders_; }

    /// =================================
    /// Setter
    /// =================================

    /// <summary>
    /// ローカル位置を設定
    /// </summary>
    void SetLocalPosition(const Vector3 &position) {
        if (transform_) {
            transform_->translation_ = position;
        }
    }

    /// <summary>
    /// ローカル回転を設定（正規化して保持）
    /// </summary>
    void SetLocalRotation(const Quaternion &rotation) {
        if (transform_) {
            transform_->SetRotationQuaternion(rotation);
        }
    }

    /// <summary>
    /// ローカルスケールを設定
    /// </summary>
    void SetLocalScale(const Vector3 &scale) {
        if (transform_) {
            transform_->scale_ = scale;
        }
    }

    /// <summary>
    /// ローカル回転をオイラー角（度, XYZ）で設定
    /// </summary>
    void SetRotationDegrees(const Vector3 &degrees) {
        if (transform_) {
            transform_->SetRotationQuaternion(Quaternion::FromEulerDegrees(degrees));
        }
    }

    void SetOffset(const Vector3 &offset) { offSet_ = offset; }

    /// <summary>
    /// 描画専用の回転オフセットを設定（ゲームプレイ用の向きは不変、ローカル空間の回転として現在の向きへ合成）
    /// </summary>
    /// <param name="offset">ローカル空間の回転オフセット</param>
    /// <param name="pivot">回転中心（ローカル軸・ワールド単位、原点からのオフセット）</param>
    void SetRenderRotationOffset(const Quaternion &offset, const Vector3 &pivot = {0.0f, 0.0f, 0.0f}) {
        renderRotationOffset_ = offset;
        renderRotationPivot_ = pivot;
        applyRenderRotationOffset_ = true;
    }

    /// <summary>
    /// 描画専用の回転オフセットを解除
    /// </summary>
    void ClearRenderRotationOffset() {
        renderRotationOffset_ = Quaternion::IdentityQuaternion();
        renderRotationPivot_ = {0.0f, 0.0f, 0.0f};
        applyRenderRotationOffset_ = false;
    }

    void SetPrefabSource(const std::string &prefabName) { prefabSource_ = prefabName; }

    void SetModel(std::unique_ptr<Object3d> obj) {
        obj3d_ = std::move(obj);
    }
    void SetModel(const std::string &filePath) {
        if (obj3d_) {
            obj3d_->SetModel(filePath);
        }
    }
    void SetTexture(const std::string &filePath, uint32_t index = 0) {
        // 空のパスは無視
        if (filePath.empty() || !obj3d_) {
            return;
        }
        obj3d_->SetTexture(filePath, index);
        // 足りなければ配列を伸ばす
        if (texturePaths_.size() <= index) {
            texturePaths_.resize(static_cast<size_t>(index) + 1);
        }
        texturePaths_[index] = filePath;
    }
    void SetAnima(const std::string &filePath) {
        if (obj3d_) {
            obj3d_->SetAnimation(filePath);
        }
    }
    void SetBlendMode(BlendMode blendMode) {
        if (obj3d_) {
            obj3d_->SetBlendMode(blendMode);
        }
    }
    void SetColor(const Vector4 &color, int index = 0) {
        if (obj3d_) {
            obj3d_->SetColor(color, index);
        }
    }
    void SetAlpha(const float &alpha, int index = 0) {
        if (!obj3d_) {
            return;
        }
        Vector4 color;
        color.x = obj3d_->GetColor().x;
        color.y = obj3d_->GetColor().y;
        color.z = obj3d_->GetColor().z;
        color.w = alpha;
        obj3d_->SetColor(color, index);
    }

    /// <summary>
    /// マテリアルグラフで描く（空で外す）
    /// </summary>
    /// <param name="graphName">グラフの名前</param>
    void SetMaterialGraph(const std::string &graphName) {
        if (obj3d_) {
            obj3d_->SetMaterialGraph(graphName);
        }
    }

    /// <summary>
    /// マテリアルグラフのパラメータを変える（このオブジェクトだけ）
    /// </summary>
    /// <param name="name">パラメータ名</param>
    /// <param name="value">値</param>
    void SetMaterialGraphParam(const std::string &name, float value);

    /// <summary>
    /// マテリアルグラフのパラメータを変える（このオブジェクトだけ）
    /// </summary>
    /// <param name="name">パラメータ名</param>
    /// <param name="value">値（色パラメータは xyzw = RGBA）</param>
    void SetMaterialGraphParam(const std::string &name, const Vector4 &value);

    void SetAnimationSpeed(float speed) {
        if (obj3d_) {
            obj3d_->SetAnimationSpeed(speed);
        }
    }
    void SetAnimationBlendDuration(float duration) {
        if (obj3d_) {
            obj3d_->SetAnimationBlendDuration(duration);
        }
    }

    void SetIsModelDraw(bool isModelDraw) { isModelDraw_ = isModelDraw; }
    void SetReflect(bool reflect) { reflect_ = reflect; }
    void SetCameraFadeEnabled(bool enabled) { cameraFadeEnabled_ = enabled; }

    /// <summary>
    /// 指定カメラに映すかを設定
    /// </summary>
    /// <param name="cameraName">カメラ名</param>
    /// <param name="visible">映すなら true</param>
    void SetVisibleInCamera(const std::string &cameraName, bool visible);

    void SetHiddenCameras(const std::vector<std::string> &cameraNames) { hiddenCameras_ = cameraNames; }

    void SetShouldSave(bool shouldSave) { shouldSave_ = shouldSave; }
    void SetPrimitive(bool isPrimitive) { isPrimitive_ = isPrimitive; }

    /// <summary>
    /// モデル生成時にオブジェクト単体の保存（jsons/ObjectDatas/名前.json）を読むか（CreateModel / CreatePrimitiveModel より前に設定）
    /// </summary>
    void SetLoadObjectDataFile(bool load) { loadObjectDataFile_ = load; }
    void SetGizmoSelectable(bool selectable) { isGizmoSelectable_ = selectable; }
    void SetIsAlive(bool flag) { isAlive_ = flag; }

    /// ===================================================
    /// 物理（リジッドボディ）
    /// ===================================================

    /// <summary>
    /// リジッドボディの物理パラメータ
    /// </summary>
    struct RigidBodyParams {
        bool enabled = false;                         // 物理挙動の有効フラグ
        bool useGravity = true;                       // 重力の適用フラグ
        bool enableRotation = false;                  // PhysicsWorld による剛体シミュレーションの有効フラグ
        float mass = 1.0f;                            // 質量
        Vector3 gravity = {0.0f, -9.8f, 0.0f};        // 重力加速度
        float linearDamping = 0.05f;                  // 速度の減衰率（毎秒）
        float angularDamping = 0.05f;                 // 角速度の減衰率（毎秒）
        float restitution = 0.0f;                     // 反発係数（0=跳ねない, 1=完全反発）
        float friction = 0.3f;                        // 摩擦係数（剛体シミュレーション時はクーロン摩擦）
        Vector3 velocity = {0.0f, 0.0f, 0.0f};        // 重心速度（ランタイム状態）
        Vector3 angularVelocity = {0.0f, 0.0f, 0.0f}; // 角速度 rad/s（ワールド空間, ランタイム状態）
    };

    /// <summary>
    /// 重力・外力・速度を積分して位置を更新（剛体シミュレーション対象は PhysicsWorld が処理）
    /// </summary>
    /// <param name="deltaTime">前フレームからの経過秒</param>
    void UpdatePhysics(float deltaTime);

    /// <summary>
    /// 次の物理ステップで加える外力（重心に作用）を加算
    /// </summary>
    void AddForce(const Vector3 &force) { accumulatedForce_ += force; }

    /// <summary>
    /// 次の物理ステップで加える外力をワールド座標の作用点つきで加算（剛体シミュレーション対象のみ回転に作用）
    /// </summary>
    void AddForceAtPosition(const Vector3 &force, const Vector3 &worldPoint) {
        accumulatedForce_ += force;
        accumulatedTorque_ += (worldPoint - GetWorldPosition()).Cross(force);
    }

    /// <summary>
    /// 次の物理ステップで加えるトルク（ワールド空間）を加算
    /// </summary>
    void AddTorque(const Vector3 &torque) { accumulatedTorque_ += torque; }

    /// <summary>
    /// 撃力をワールド座標の作用点つきで加算（次の物理ステップで速度・角速度へ即時反映、剛体シミュレーション対象のみ）
    /// </summary>
    void AddImpulseAtPosition(const Vector3 &impulse, const Vector3 &worldPoint) {
        accumulatedImpulse_ += impulse;
        accumulatedAngularImpulse_ += (worldPoint - GetWorldPosition()).Cross(impulse);
    }

    /// <summary>
    /// リジッドボディの有効/無効を設定
    /// </summary>
    void SetRigidBody(bool enable) { rigidBody_.enabled = enable; }
    bool IsRigidBody() const { return rigidBody_.enabled; }
    RigidBodyParams &GetRigidBody() { return rigidBody_; }

    /// <summary>
    /// 衝突時の押し出しの有効/無効を設定（各コライダーの OnCollision を上書き）
    /// </summary>
    void SetResolveCollision(bool enable);
    bool IsResolveCollision() const { return resolveCollision_; }

    /// ===================================================
    /// 足IK（接地）
    /// ===================================================

    /// <summary>
    /// 足IKを解く。ワールド行列が確定してから、描画（＝スキニング）より前に呼ぶこと。
    /// 足IKを持っていない・無効なオブジェクトでは何もしない
    /// </summary>
    void SolveFootIk();

    /// <summary>
    /// 足IKの設定を取得する。まだ持っていなければ作って返す
    /// （スキンモデルでなければ nullptr）
    /// </summary>
    /// <returns>FootIkSolver*: 足IKソルバ</returns>
    FootIkSolver *AcquireFootIk();

    /// <summary>足IKを持っているか（持っていないオブジェクトでは nullptr が返る）</summary>
    /// <returns>FootIkSolver*: 足IKソルバ。未設定なら nullptr</returns>
    FootIkSolver *GetFootIk() const { return footIk_.get(); }

    /// ===================================================
    /// 注視IK（頭を見る先へ向ける）
    /// ===================================================

    /// <summary>
    /// 注視IKを解く。足IKと同じく、ワールド行列が確定してからスキニングより前に呼ぶ。
    /// 体の正面は「回転 × (+Z)」として扱う
    /// </summary>
    void SolveLookAt();

    /// <summary>
    /// 注視IKを取得する。まだ持っていなければ作って返す（スキンモデルでなければ nullptr）
    /// </summary>
    /// <returns>LookAtSolver*: 注視IK</returns>
    LookAtSolver *AcquireLookAt();

    /// <summary>注視IKを持っているか（持っていなければ nullptr）</summary>
    LookAtSolver *GetLookAt() const { return lookAt_.get(); }

    /// <summary>
    /// 注視IKを「既定で使う」状態にする（ゲーム側のキャラ用）。
    /// 保存済みの設定があればそれを尊重し、無ければジョイントを拾って有効にする
    /// </summary>
    /// <returns>LookAtSolver*: 注視IK（スキンモデルでなければ nullptr）</returns>
    LookAtSolver *EnableLookAtByDefault();

    /// <summary>見る先を設定する（注視IKを持っていなければ何もしない）</summary>
    /// <param name="targetWorld">見る先（ワールド）</param>
    void SetLookAtTarget(const Vector3 &targetWorld);

    /// <summary>見る先を外す（なめらかに正面へ戻る）</summary>
    void ClearLookAtTarget();

    /// ===================================================
    /// 手のIK（手首を目標へ伸ばす）
    /// ===================================================

    /// <summary>
    /// 手のIKを解く。注視IKの後（背骨の向きが決まってから）・揺れ物より前に呼ぶ
    /// </summary>
    void SolveHandIk();

    /// <summary>
    /// 手のIKを取得する。まだ持っていなければ作って返す（スキンモデルでなければ nullptr）
    /// </summary>
    /// <returns>HandIkSolver*: 手のIK</returns>
    HandIkSolver *AcquireHandIk();

    /// <summary>手のIKを持っているか（持っていなければ nullptr）</summary>
    HandIkSolver *GetHandIk() const { return handIk_.get(); }

    /// <summary>
    /// 手首を運ぶ先を設定する（手のIKを持っていなければ何もしない）。毎フレーム呼んでよい
    /// </summary>
    /// <param name="limbLabel">腕の呼び名（自動で拾った場合は "左手" / "右手"）</param>
    /// <param name="targetWorld">手首を運ぶ先（ワールド）</param>
    void SetHandIkTarget(const std::string &limbLabel, const Vector3 &targetWorld);

    /// <summary>手首の目標をすべて外す（なめらかにアニメーションどおりへ戻る）</summary>
    void ClearHandIkTargets();

    /// ===================================================
    /// 揺れ物（髪・布・しっぽ）
    /// ===================================================

    /// <summary>
    /// 揺れ物を解く。注視IKの後（頭の向きが決まってから髪を揺らす）・スキニングより前に呼ぶ
    /// </summary>
    void SolveSpringBone();

    /// <summary>
    /// 揺れ物を取得する。まだ持っていなければ作って返す（スキンモデルでなければ nullptr）
    /// </summary>
    /// <returns>SpringBoneSolver*: 揺れ物</returns>
    SpringBoneSolver *AcquireSpringBone();

    /// <summary>揺れ物を持っているか（持っていなければ nullptr）</summary>
    SpringBoneSolver *GetSpringBone() const { return springBone_.get(); }

    /// <summary>揺れをリセットする（瞬間移動させた直後など。持っていなければ何もしない）</summary>
    void ResetSpringBone();

    /// ===================================================
    /// アニメーションのステートマシン
    /// ===================================================

    /// <summary>
    /// ステートマシンを付ける（空文字で外す）。ファイルは jsons/AnimationStateMachine/名前.json
    /// </summary>
    /// <param name="assetName">ステートマシンのファイル名（拡張子なし）</param>
    /// <returns>bool: 付けられたら true（ファイルが無い・スキンモデルでなければ false）</returns>
    bool SetAnimationStateMachine(const std::string &assetName);

    /// <summary>付いているステートマシン（無ければ nullptr）。パラメータはここへ渡す</summary>
    AnimationStateMachineRunner *GetAnimationStateMachine() const { return animStateMachine_.get(); }

  private:
    /// <summary>
    /// 描画専用の位置・回転オフセットを transform_ へ当てる。
    /// 元の値を受け取って返すので、使い終わったら RestoreRenderTransform へ渡すこと
    /// </summary>
    /// <param name="outOriginalPosition">当てる前の位置</param>
    /// <param name="outOriginalRotation">当てる前の回転</param>
    /// <returns>bool: 実際に当てたなら true（false なら戻す必要も無い）</returns>
    bool ApplyRenderTransform(Vector3 &outOriginalPosition, Quaternion &outOriginalRotation);

    /// <summary>
    /// ApplyRenderTransform で当てたオフセットを取り消す
    /// </summary>
    /// <param name="originalPosition">当てる前の位置</param>
    /// <param name="originalRotation">当てる前の回転</param>
    void RestoreRenderTransform(const Vector3 &originalPosition, const Quaternion &originalRotation);

    void DebugObject();
    void ShowFileSelector();
    // ブレンドモードの選択UI
    void ShowBlendModeCombo(BlendMode &currentMode);

    // --- 物理 ---
    /// <summary>
    /// 衝突相手からの押し出しと速度補正
    /// </summary>
    void ResolveCollisionWith(ColliderBase *self, ColliderBase *pOther);

    /// <summary>
    /// 全コライダーの OnCollision に押し出し処理を設定
    /// </summary>
    void InstallResolveCallbacks();

    /// <summary>
    /// 全コライダーの OnCollision を解除
    /// </summary>
    void ClearResolveCallbacks();

    /// <summary>
    /// 物理パラメータを objectData_ へ保存
    /// </summary>
    void SavePhysics();

    /// <summary>
    /// 物理パラメータを objectData_ から読み込み
    /// </summary>
    void LoadPhysics();

    // --- 足IK ---
    /// <summary>足IKの設定を objectData_ へ保存</summary>
    void SaveFootIk();
    /// <summary>足IKの設定を objectData_ から読み込み</summary>
    void LoadFootIk();
    /// <summary>注視IKの設定を objectData_ へ保存 / から読み込み</summary>
    void SaveLookAt();
    void LoadLookAt();
    /// <summary>手のIKの設定を objectData_ へ保存 / から読み込み</summary>
    void SaveHandIk();
    void LoadHandIk();
    /// <summary>揺れ物の設定を objectData_ へ保存 / から読み込み</summary>
    void SaveSpringBone();
    void LoadSpringBone();
    /// <summary>ステートマシンの名前を objectData_ へ保存 / から読み込み</summary>
    void SaveAnimStateMachine();
    void LoadAnimStateMachine();

    bool shouldSave_ = true;
    bool isGizmoSelectable_ = true;
    BlendMode blendMode_ = BlendMode::Normal;
    std::string parentName_{};
    std::string prefabSource_{}; // 置いたときのプレハブ名（「プレハブへ反映」「置き直す」に使う）

    std::vector<std::unique_ptr<ColliderBase>> colliders_;

    // --- 物理（リジッドボディ）状態 ---
    RigidBodyParams rigidBody_;                              // 物理パラメータ
    Vector3 accumulatedForce_ = {0.0f, 0.0f, 0.0f};          // 1フレーム分の外力（重心に作用）
    Vector3 accumulatedTorque_ = {0.0f, 0.0f, 0.0f};         // 1フレーム分のトルク（原点まわり）
    Vector3 accumulatedImpulse_ = {0.0f, 0.0f, 0.0f};        // 次ステップで加える撃力
    Vector3 accumulatedAngularImpulse_ = {0.0f, 0.0f, 0.0f}; // 次ステップで加える角撃力（原点まわり）
    bool resolveCollision_ = false;                          // 衝突時に押し出すか

    Vector3 editorRotationDegrees_ = {0.0f, 0.0f, 0.0f}; // インスペクタ表示用の回転（度）

    // --- 足IK ---
    // 使うオブジェクトだけが持つ（スキンモデル以外では生成しない）
    std::unique_ptr<FootIkSolver> footIk_;

    // --- 注視IK ---（使うオブジェクトだけが持つ）
    std::unique_ptr<LookAtSolver> lookAt_;

    // --- 手のIK ---（使うオブジェクトだけが持つ）
    std::unique_ptr<HandIkSolver> handIk_;

    // --- 揺れ物 ---（使うオブジェクトだけが持つ）
    std::unique_ptr<SpringBoneSolver> springBone_;

    // --- アニメーションのステートマシン ---（付けたオブジェクトだけが持つ）
    std::unique_ptr<AnimationStateMachineRunner> animStateMachine_;

    // --- メタボール ---（CreateMetaBallModel で作った物だけが持つ）
    std::unique_ptr<MetaBallSource> metaBall_;

    // スケールにイージングを適用してモーションを確認するためのデバッグ用状態
    struct ScaleEaseState {
        // EasingType enumの範囲（0〜30）＋Amplitude拡張（31〜33）をまとめて管理するインデックス
        // 31 = InElasticAmplitude, 32 = OutElasticAmplitude, 33 = InOutElasticAmplitude
        int selectedMode = 32; // デフォルト: OutElasticAmplitude
        float totalTime = 1.0f;
        float currentTime = 0.0f;
        bool isActive = false;

        // 通常イージング（start → end 補間）用スケール値
        Vector3 startScale = {1.0f, 1.0f, 1.0f};
        Vector3 endScale = {2.0f, 2.0f, 2.0f};

        // ElasticAmplitude系（ぷよぷよ）用パラメータ
        Vector3 amplitude = {0.5f, 0.5f, 0.5f};
        float period = 0.3f;

        // スタートボタン押下時のスケールを記録（Amplitude系の基準点）
        Vector3 baseScale = {1.0f, 1.0f, 1.0f};
    };

    Vector3 offSet_ = {0.0f, 0.0f, 0.0f};

    // 描画専用の回転オフセット（ゲームプレイ用の向きには影響しない。描画時のみ適用）
    Quaternion renderRotationOffset_ = Quaternion::IdentityQuaternion(); // ローカル空間の追加回転
    Vector3 renderRotationPivot_ = {0.0f, 0.0f, 0.0f};                   // 回転中心（原点からのオフセット）
    bool applyRenderRotationOffset_ = false;                             // 描画回転オフセットを適用するか

    ScaleEaseState scaleEase_{};

    // スケールイージングテストのImGuiウィジェットを描画し再生状態を更新する
    void DrawScaleEaseImGui();

    // 足IK（接地）の設定UIを描画する。インスペクタの「物理」タブから呼ばれる
    void DrawFootIkImGui();

    // 注視IKの設定UIを描画する。インスペクタの「物理」タブから呼ばれる
    void DrawLookAtImGui();

    // 手のIKの設定UIを描画する。インスペクタの「物理」タブから呼ばれる
    void DrawHandIkImGui();

    // 揺れ物の設定UIを描画する。インスペクタの「物理」タブから呼ばれる
    void DrawSpringBoneImGui();

    // ステートマシンの選択と実行中の様子。インスペクタの「見た目」タブのアニメーションから呼ばれる
    void DrawAnimStateMachineImGui();
};
} // namespace Hagine
