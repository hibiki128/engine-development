#define NOMINMAX
#include "BaseObject.h"
#include "BaseObjectManager.h"
#include "browser/ShowFolder.h"
#include "collider/CollisionManager.h"
#include "debug/profiler/CpuProfiler.h"
#include "frame/Frame.h"
#include "metaball/MetaBallSource.h"
#include "model/material/Material.h"
#include "object/Object3dInstancing.h"
#include "scene/SceneManager.h"
#include "utility/debug/imgui/DebugUIHelper.h"
#include "utility/debug/imgui/ImGuiNotification.h"
#include <algorithm>
#include <render/material/MaterialGraphManager.h>
#ifdef USE_IMGUI
#include "utility/debug/imgui/AssetDragDrop.h"
#include <asset/AssetPath.h>
#include <graphics/texture/TextureManager.h>
#include <imgui_internal.h>
#include <implot.h>
#endif // DEBUG

// オブジェクト・マテリアル・コライダー・アニメーションの保存／読み込み（JSON）。
namespace Hagine {
void BaseObject::SaveToJson() {
    // JSONデータを扱うハンドラを作成。メタボールの動的モデルにはファイルパスが無いので目印を書く
    modelPath_ = metaBall_ ? std::string(kMetaBallModelTag) : obj3d_->GetModelFilePath();
    // 連番を付ける前の名前で保存する（enemy_0 で調整しても enemy, enemy_1 … 全員に効く）
    objectData_ = std::make_unique<DataHandler>("ObjectDatas", dataName_);
    objectData_->Save<std::string>("modelName", modelPath_);
    objectData_->Save<std::string>("objectName", dataName_);
    objectData_->Save<Vector3>("translation", transform_->translation_);
    objectData_->Save<Quaternion>("rotation", transform_->quaternionRotation_);
    objectData_->Save<Vector3>("scale", transform_->scale_);
    objectData_->Save<bool>("Lighting", isLighting_);
    objectData_->Save<PrimitiveType>("PrimitiveType", type_);
    objectData_->Save<bool>("skeletonDraw", skeletonDraw_);
    objectData_->Save<bool>("isModelDraw", isModelDraw_);
    objectData_->Save<bool>("isWireframe", isWireframe_);
    objectData_->Save<bool>("isRainbow", isRainbow_);
    objectData_->Save<bool>("isGizmoSelectable", isGizmoSelectable_);
    objectData_->Save<std::string>("prefabSource", prefabSource_);
    if (pParent_) {
        objectData_->Save<std::string>("parentName", pParent_->GetName());
    }
    for (int i = 0; i < int(obj3d_->GetMaterialCount()); i++) {
        // 保存のたびに push_back すると texturePaths_ が肥大化するので、サイズを合わせて代入する
        if (static_cast<int>(texturePaths_.size()) <= i)
            texturePaths_.resize(i + 1);
        texturePaths_[i] = obj3d_->GetTextureFilePath(i);
        objectData_->Save<std::string>("textureName_" + std::to_string(i), texturePaths_[i]);
        objectData_->Save("color_" + std::to_string(i), GetColor(i));
    }

    objectData_->Save<bool>("isLighting", isLighting_);
    objectData_->Save<bool>("cameraFade", cameraFadeEnabled_);
    objectData_->Save("hiddenCameras", hiddenCameras_);
    objectData_->Save<int>("blendMode", static_cast<int>(blendMode_));

    SaveParentChildRelationship();

    // 物理（リジッドボディ）情報を保存
    SavePhysics();

    // 足IK（接地）の設定を保存
    SaveFootIk();
    SaveLookAt();
    SaveHandIk();
    SaveSpringBone();
    SaveAnimStateMachine();

    // マテリアル（ノーマルマップ関連）情報を保存
    SaveMaterials();

    // コライダー情報を保存
    SaveColliders();

    // メタボールの要素とグループ設定を保存
    if (metaBall_) {
        metaBall_->SaveToFile(dataName_);
    }
    objectData_->Flush();
}

// ===================================================
//  シーンファイル用の状態（Serialize / Deserialize）
// ===================================================
//
// キーはグループごとに入れ子にして、何の値かが JSON を見ただけで分かるようにしてある。
// 読むときは「書いていないキーは今の値のまま」にするので、項目を足しても古いファイルが読める。

nlohmann::json BaseObject::Serialize() const {
    json state = json::object();
    state["name"] = objectName_;
    state["parent"] = pParent_ ? pParent_->objectName_ : std::string();

    // 作り直しに要る情報（キーは BaseObjectManager::CreateObjectFromState と同じ）
    state["modelPath"] = isPrimitive_ ? std::string() : modelPath_;
    state["isPrimitive"] = isPrimitive_;
    state["primitiveType"] = static_cast<int>(type_);
    state["prefabSource"] = prefabSource_;
    state["gizmoSelectable"] = isGizmoSelectable_;

    json &transform = state["transform"];
    transform["translation"] = transform_->translation_;
    transform["rotation"] = transform_->quaternionRotation_;
    transform["scale"] = transform_->scale_;
    transform["inheritTranslation"] = transform_->inheritTranslation_;
    transform["inheritRotation"] = transform_->inheritRotation_;
    transform["inheritScale"] = transform_->inheritScale_;

    json &render = state["render"];
    render["visible"] = isModelDraw_;
    render["lighting"] = isLighting_;
    render["wireframe"] = isWireframe_;
    render["rainbow"] = isRainbow_;
    render["skeleton"] = skeletonDraw_;
    render["cameraFade"] = cameraFadeEnabled_;
    render["hiddenCameras"] = hiddenCameras_;
    render["blendMode"] = static_cast<int>(blendMode_);

    // マテリアルごとのテクスチャ・色・法線マップ・UV。
    // メタボールのように素のマテリアルを使わない物は書かない
    if (obj3d_ && HasInspectorMaterial()) {
        json materials = json::array();
        for (uint32_t i = 0; i < static_cast<uint32_t>(obj3d_->GetMaterialCount()); ++i) {
            json material;
            material["texture"] = obj3d_->GetTextureFilePath(i);
            material["color"] = obj3d_->GetColor(static_cast<int>(i));
            if (Material *mat = obj3d_->GetMaterial(i)) {
                const MaterialData &md = mat->GetMaterialData();
                material["normalMap"] = md.hasNormalMapTexture ? md.normalMapFilePath : std::string();
                material["enableNormalMap"] = md.enableNormalMap;
                material["enableProceduralNormal"] = md.enableProceduralNormal;
                material["proceduralScale"] = md.proceduralScale;
                material["normalStrength"] = md.normalStrength;
                material["enableToon"] = md.enableToon;
                material["emissiveStrength"] = md.emissiveStrength;
                material["uvSize"] = md.uvSize;
                material["uvPosition"] = md.uvPosition;
                material["uvRotate"] = md.uvRotate;
            }
            materials.push_back(std::move(material));
        }
        state["materials"] = std::move(materials);

        // マテリアルグラフ（使っているときだけ）
        if (const std::string &graphName = obj3d_->GetMaterialGraphName(); !graphName.empty()) {
            json graph = json::object();
            graph["name"] = graphName;
            json params = json::object();
            if (const MaterialGraphInstance *pGraph = obj3d_->GetMaterialGraph()) {
                for (const auto &[paramName, value] : pGraph->GetOverrides()) {
                    params[paramName] = value;
                }
            }
            graph["params"] = std::move(params);
            state["materialGraph"] = std::move(graph);
        }
    }

    // 速度・角速度はランタイム状態のため対象外
    json &physics = state["physics"];
    physics["rigidBody"] = rigidBody_.enabled;
    physics["useGravity"] = rigidBody_.useGravity;
    physics["enableRotation"] = rigidBody_.enableRotation;
    physics["mass"] = rigidBody_.mass;
    physics["gravity"] = rigidBody_.gravity;
    physics["linearDamping"] = rigidBody_.linearDamping;
    physics["angularDamping"] = rigidBody_.angularDamping;
    physics["restitution"] = rigidBody_.restitution;
    physics["friction"] = rigidBody_.friction;
    physics["resolveCollision"] = resolveCollision_;

    // コライダーもシーンファイルに入れる（jsons/Collider/ はオブジェクト名で共有されるので、
    // 別のシーンに同じ名前の物があると設定が混ざってしまう）
    state["colliders"] = CaptureColliderState();

    // 使っている物だけ書く（使っていない物のキーでファイルを太らせない）
    if (footIk_) {
        state["footIk"] = footIk_->ToJson();
    }
    if (lookAt_) {
        state["lookAt"] = lookAt_->ToJson();
    }
    if (handIk_) {
        state["handIk"] = handIk_->ToJson();
    }
    if (springBone_) {
        state["springBone"] = springBone_->ToJson();
    }
    if (animStateMachine_) {
        state["animStateMachine"] = animStateMachine_->GetAssetName();
    }
    // メタボールはメッシュではなく要素リストとグループ設定を書く（modelPath は読み込み側が種類を見分ける目印）
    if (metaBall_) {
        state["modelPath"] = kMetaBallModelTag;
        state["isPrimitive"] = false;
        state["metaBall"] = metaBall_->Serialize();
    }
    return state;
}

void BaseObject::Deserialize(const json &state) {
    if (!state.is_object()) {
        return;
    }

    prefabSource_ = state.value("prefabSource", prefabSource_);
    isGizmoSelectable_ = state.value("gizmoSelectable", isGizmoSelectable_);

    if (const auto transform = state.find("transform"); transform != state.end() && transform->is_object()) {
        transform_->translation_ = transform->value("translation", transform_->translation_);
        transform_->quaternionRotation_ = transform->value("rotation", transform_->quaternionRotation_);
        transform_->scale_ = transform->value("scale", transform_->scale_);
        transform_->inheritTranslation_ = transform->value("inheritTranslation", transform_->inheritTranslation_);
        transform_->inheritRotation_ = transform->value("inheritRotation", transform_->inheritRotation_);
        transform_->inheritScale_ = transform->value("inheritScale", transform_->inheritScale_);
        // 初回の全体更新より前にコライダー構築や位置の問い合わせが来ても、単位行列のままにならないようにする
        transform_->UpdateMatrix();
    }

    if (const auto render = state.find("render"); render != state.end() && render->is_object()) {
        isModelDraw_ = render->value("visible", isModelDraw_);
        isLighting_ = render->value("lighting", isLighting_);
        isWireframe_ = render->value("wireframe", isWireframe_);
        isRainbow_ = render->value("rainbow", isRainbow_);
        skeletonDraw_ = render->value("skeleton", skeletonDraw_);
        cameraFadeEnabled_ = render->value("cameraFade", cameraFadeEnabled_);
        hiddenCameras_ = render->value("hiddenCameras", hiddenCameras_);
        blendMode_ = static_cast<BlendMode>(render->value("blendMode", static_cast<int>(blendMode_)));
    }

    if (const auto materials = state.find("materials"); materials != state.end() && materials->is_array() && obj3d_) {
        // モデルを差し替えてマテリアル数が変わっていても、収まる範囲だけ戻す
        const size_t count = (std::min)(materials->size(), static_cast<size_t>(obj3d_->GetMaterialCount()));
        for (size_t i = 0; i < count; ++i) {
            const json &material = (*materials)[i];
            const uint32_t index = static_cast<uint32_t>(i);

            SetTexture(material.value("texture", std::string()), index);
            if (material.contains("color")) {
                SetColor(material["color"].get<Vector4>(), static_cast<int>(index));
            }

            Material *mat = obj3d_->GetMaterial(index);
            if (!mat) {
                continue;
            }
            MaterialData &md = mat->GetMaterialData();
            // 法線マップ画像があればテクスチャを読み込む。フラグ類はその副作用より保存値を優先する
            const std::string normalMap = material.value("normalMap", std::string());
            if (!normalMap.empty()) {
                mat->SetNormalMap(normalMap);
            }
            md.enableNormalMap = material.value("enableNormalMap", md.enableNormalMap);
            md.enableProceduralNormal = material.value("enableProceduralNormal", md.enableProceduralNormal);
            md.proceduralScale = material.value("proceduralScale", md.proceduralScale);
            mat->SetNormalStrength(material.value("normalStrength", md.normalStrength));
            md.enableToon = material.value("enableToon", md.enableToon);
            md.emissiveStrength = material.value("emissiveStrength", md.emissiveStrength);
            md.uvSize = material.value("uvSize", md.uvSize);
            md.uvPosition = material.value("uvPosition", md.uvPosition);
            md.uvRotate = material.value("uvRotate", md.uvRotate);
        }
    }

    // マテリアルグラフ
    if (obj3d_) {
        const auto graph = state.find("materialGraph");
        if (graph != state.end() && graph->is_object()) {
            obj3d_->SetMaterialGraph(graph->value("name", std::string()));
            if (MaterialGraphInstance *pGraph = obj3d_->GetMaterialGraph()) {
                pGraph->ClearParams();
                if (const auto params = graph->find("params"); params != graph->end() && params->is_object()) {
                    for (const auto &[paramName, value] : params->items()) {
                        pGraph->SetParam(paramName, value.get<Vector4>());
                    }
                }
            }
        } else if (state.contains("materials")) {
            obj3d_->SetMaterialGraph(std::string());
        }
    }

    bool resolveCollision = resolveCollision_;
    if (const auto physics = state.find("physics"); physics != state.end() && physics->is_object()) {
        rigidBody_.enabled = physics->value("rigidBody", rigidBody_.enabled);
        rigidBody_.useGravity = physics->value("useGravity", rigidBody_.useGravity);
        rigidBody_.enableRotation = physics->value("enableRotation", rigidBody_.enableRotation);
        rigidBody_.mass = physics->value("mass", rigidBody_.mass);
        rigidBody_.gravity = physics->value("gravity", rigidBody_.gravity);
        rigidBody_.linearDamping = physics->value("linearDamping", rigidBody_.linearDamping);
        rigidBody_.angularDamping = physics->value("angularDamping", rigidBody_.angularDamping);
        rigidBody_.restitution = physics->value("restitution", rigidBody_.restitution);
        rigidBody_.friction = physics->value("friction", rigidBody_.friction);
        rigidBody_.velocity = {0.0f, 0.0f, 0.0f};
        rigidBody_.angularVelocity = {0.0f, 0.0f, 0.0f};
        resolveCollision = physics->value("resolveCollision", resolveCollision);
    }

    // コライダーはモデルが揃ってから戻す（メッシュコライダーはモデルから三角形を組み直すため）
    if (const auto colliders = state.find("colliders"); colliders != state.end()) {
        RestoreColliderState(*colliders);
    }
    // 押し出しはコライダーのコールバックで行うので、コライダーが揃ってから仕込む
    if (resolveCollision != resolveCollision_ || resolveCollision) {
        SetResolveCollision(resolveCollision);
    }

    if (const auto footIk = state.find("footIk"); footIk != state.end()) {
        if (FootIkSolver *pSolver = AcquireFootIk()) {
            pSolver->FromJson(*footIk);
        }
    }
    if (const auto lookAt = state.find("lookAt"); lookAt != state.end()) {
        if (LookAtSolver *pSolver = AcquireLookAt()) {
            pSolver->FromJson(*lookAt);
        }
    }
    if (const auto handIk = state.find("handIk"); handIk != state.end()) {
        if (HandIkSolver *pSolver = AcquireHandIk()) {
            pSolver->FromJson(*handIk);
        }
    }
    if (const auto springBone = state.find("springBone"); springBone != state.end()) {
        if (SpringBoneSolver *pSolver = AcquireSpringBone()) {
            pSolver->FromJson(*springBone);
        }
    }
    if (const auto stateMachine = state.find("animStateMachine"); stateMachine != state.end() && stateMachine->is_string()) {
        SetAnimationStateMachine(stateMachine->get<std::string>());
    }
    if (metaBall_) {
        if (const auto metaBall = state.find("metaBall"); metaBall != state.end()) {
            metaBall_->Deserialize(*metaBall);
        }
    }
}

void BaseObject::LoadFromJson(const std::string &folderPath, const std::string &jsonName) {
    // JSONデータを扱うハンドラを作成
    objectData_ = std::make_unique<DataHandler>(folderPath, jsonName);

    // 基本トランスフォームを読み込み
    transform_->translation_ = objectData_->Load<Vector3>("translation", {0.0f, 0.0f, 0.0f});
    transform_->quaternionRotation_ = objectData_->Load<Quaternion>("rotation", Quaternion::IdentityQuaternion());
    transform_->scale_ = objectData_->Load<Vector3>("scale", {1.0f, 1.0f, 1.0f});

    // 読み込んだTRSをワールド行列へ即反映する（LoadFromJson() と同じ理由）
    transform_->UpdateMatrix();

    isLighting_ = objectData_->Load<bool>("Lighting", true);
    type_ = objectData_->Load<PrimitiveType>("PrimitiveType", type_);
    skeletonDraw_ = objectData_->Load<bool>("skeletonDraw", false);
    isModelDraw_ = objectData_->Load<bool>("isModelDraw", true);
    isWireframe_ = objectData_->Load<bool>("isWireframe", isWireframe_);
    isRainbow_ = objectData_->Load<bool>("isRainbow", isRainbow_);
    isGizmoSelectable_ = objectData_->Load<bool>("isGizmoSelectable", isGizmoSelectable_);
    prefabSource_ = objectData_->Load<std::string>("prefabSource", "");
    parentName_ = objectData_->Load<std::string>("parentName", "");

    // モデルパスをJSONから読み込み（既に設定されている場合は上書きしない）
    std::string loadedModelPath = objectData_->Load<std::string>("modelName", "");
    if (!loadedModelPath.empty()) {
        modelPath_ = loadedModelPath;
    }

    // 現在のmodelPath_の状態でプリミティブかどうかを判断
    if (modelPath_.empty()) {
        // プリミティブの場合
        isPrimitive_ = true;
        if (texturePaths_.empty()) {
            texturePaths_.resize(1);
            texturePaths_[0] = objectData_->Load<std::string>("textureName_0", "debug/uvChecker.png");
        } else {
            texturePaths_[0] = objectData_->Load<std::string>("textureName_0", texturePaths_[0]);
        }
    } else {
        // 3Dモデルの場合
        isPrimitive_ = false;
        // obj3d_が既に作成されている場合のみテクスチャパスを読み込み
        if (obj3d_ && obj3d_->GetMaterialCount() > 0) {
            texturePaths_.resize(obj3d_->GetMaterialCount());
            for (int i = 0; i < texturePaths_.size(); i++) {
                texturePaths_[i] = objectData_->Load<std::string>("textureName_" + std::to_string(i), texturePaths_[i]);
            }
        }
    }

    isLighting_ = objectData_->Load<bool>("isLighting", true);
    cameraFadeEnabled_ = objectData_->Load<bool>("cameraFade", true);
    hiddenCameras_ = objectData_->Load<std::vector<std::string>>("hiddenCameras", {});
    blendMode_ = static_cast<BlendMode>(objectData_->Load<int>("blendMode", int(BlendMode::Normal)));

    LoadParentChildRelationship();

    // 物理（リジッドボディ）情報を読み込み
    LoadPhysics();

    // 足IK（接地）の設定を読み込み
    LoadFootIk();
    LoadLookAt();
    LoadHandIk();
    LoadSpringBone();
    LoadAnimStateMachine();

    // コライダー情報を読み込み
    LoadColliders();

    // 押し出しが有効ならコライダーにコールバックを仕込む（コライダー生成後に行う）
    if (resolveCollision_) {
        InstallResolveCallbacks();
    }
}

void BaseObject::SaveMaterials() {
    if (!objectData_ || !obj3d_) {
        return;
    }

    // マテリアルごとのノーマルマップ関連設定を保存する
    for (int i = 0; i < static_cast<int>(obj3d_->GetMaterialCount()); ++i) {
        Material *mat = obj3d_->GetMaterial(i);
        if (!mat)
            continue;

        const MaterialData &md = mat->GetMaterialData();
        std::string prefix = "material_" + std::to_string(i) + "_";

        objectData_->Save<bool>(prefix + "enableNormalMap", md.enableNormalMap);
        objectData_->Save<std::string>(prefix + "normalMapPath", md.hasNormalMapTexture ? md.normalMapFilePath : "");
        objectData_->Save<bool>(prefix + "enableProceduralNormal", md.enableProceduralNormal);
        objectData_->Save<float>(prefix + "proceduralScale", md.proceduralScale);
        objectData_->Save<float>(prefix + "normalStrength", md.normalStrength);
        objectData_->Save<bool>(prefix + "enableToon", md.enableToon);
        objectData_->Save<float>(prefix + "emissiveStrength", md.emissiveStrength);

        // UV（タイリング・オフセット・回転）
        objectData_->Save<Vector2>(prefix + "uvSize", md.uvSize);
        objectData_->Save<Vector2>(prefix + "uvPosition", md.uvPosition);
        objectData_->Save<float>(prefix + "uvRotate", md.uvRotate);
    }
}

void BaseObject::LoadMaterials() {
    if (!objectData_ || !obj3d_) {
        return;
    }

    // マテリアルごとのノーマルマップ関連設定を読み込む
    // （キーが存在しない場合は現在値を既定にして何も変えない）
    for (int i = 0; i < static_cast<int>(obj3d_->GetMaterialCount()); ++i) {
        Material *mat = obj3d_->GetMaterial(i);
        if (!mat)
            continue;

        MaterialData &md = mat->GetMaterialData();
        std::string prefix = "material_" + std::to_string(i) + "_";

        // 法線マップ画像が保存されていればテクスチャを読み込んで有効化する
        std::string nmPath = objectData_->Load<std::string>(prefix + "normalMapPath", "");
        if (!nmPath.empty()) {
            mat->SetNormalMap(nmPath);
        }

        // フラグ類は SetNormalMap の副作用より保存値を優先する
        md.enableNormalMap = objectData_->Load<bool>(prefix + "enableNormalMap", md.enableNormalMap);
        md.enableProceduralNormal = objectData_->Load<bool>(prefix + "enableProceduralNormal", md.enableProceduralNormal);
        md.proceduralScale = objectData_->Load<float>(prefix + "proceduralScale", md.proceduralScale);
        mat->SetNormalStrength(objectData_->Load<float>(prefix + "normalStrength", md.normalStrength));
        // 後から足した項目なので、キーが無い既存データでは現在値（既定は適用する）のままにする
        md.enableToon = objectData_->Load<bool>(prefix + "enableToon", md.enableToon);
        md.emissiveStrength = objectData_->Load<float>(prefix + "emissiveStrength", md.emissiveStrength);

        // UV（タイリング・オフセット・回転）。uvTransform は Draw で毎フレーム組み直される
        md.uvSize = objectData_->Load<Vector2>(prefix + "uvSize", md.uvSize);
        md.uvPosition = objectData_->Load<Vector2>(prefix + "uvPosition", md.uvPosition);
        md.uvRotate = objectData_->Load<float>(prefix + "uvRotate", md.uvRotate);
        // 画像未指定のまま有効な状態は albedo 流用として正規の設定なので落とさない
        // （Material::GetNormalMapIndex が albedo を t3 に束ねる）
    }
}

namespace {
/// <summary>
/// コライダー保存JSONのファイル名を分解する。
/// 形式は「&lt;オブジェクト名&gt;_&lt;種別&gt;Collider_&lt;連番&gt;」
/// </summary>
/// <param name="stem">拡張子を除いたファイル名</param>
/// <param name="objectName">持ち主のオブジェクト名</param>
/// <param name="outType">形状種別の出力先</param>
/// <param name="outIndex">連番の出力先</param>
/// <returns>bool: このオブジェクトのコライダーとして解釈できたら true</returns>
bool ParseColliderFileName(const std::string &stem, const std::string &objectName,
                           ColliderType &outType, int &outIndex) {
    const std::string prefix = objectName + "_";
    if (stem.size() <= prefix.size() || stem.compare(0, prefix.size(), prefix) != 0) {
        return false;
    }

    // 残りは "<種別>Collider_<連番>" になっているはず
    const std::string rest = stem.substr(prefix.size());
    const std::string separator = "Collider_";
    const size_t sep = rest.rfind(separator);
    if (sep == std::string::npos) {
        return false;
    }

    // 連番以外が続くもの（名前の頭がたまたま一致した別オブジェクトのファイル）は弾く
    const std::string indexText = rest.substr(sep + separator.size());
    if (indexText.empty() || indexText.size() > 9 ||
        indexText.find_first_not_of("0123456789") != std::string::npos) {
        return false;
    }

    const std::string typeName = rest.substr(0, sep);
    for (ColliderType type : {ColliderType::Sphere, ColliderType::AABB, ColliderType::OBB,
                              ColliderType::Cylinder, ColliderType::Mesh}) {
        if (typeName == ColliderTypeName(type)) {
            outType = type;
            outIndex = std::stoi(indexText);
            return true;
        }
    }
    return false;
}

/// <summary>
/// 保存済みコライダーJSONの情報
/// </summary>
struct SavedColliderFile {
    std::string name;  // コライダー名（＝拡張子を除いたファイル名）
    ColliderType type; // 形状種別
    int index;         // 連番
};

/// <summary>
/// jsons/Collider/ から、指定オブジェクトのコライダーJSONを連番順に列挙する
/// </summary>
/// <param name="objectName">持ち主のオブジェクト名</param>
/// <returns>std::vector&lt;SavedColliderFile&gt;: 見つかったJSONの一覧</returns>
std::vector<SavedColliderFile> ListSavedColliderFiles(const std::string &objectName) {
    std::vector<SavedColliderFile> found;
    if (objectName.empty()) {
        return found;
    }

    const std::string folder = AssetPath::JsonRoot() + "/Collider";
    std::error_code ec;
    if (!fs::is_directory(folder, ec)) {
        return found;
    }

    for (const auto &entry : fs::directory_iterator(folder, ec)) {
        if (ec) {
            break;
        }
        if (!entry.is_regular_file() || entry.path().extension() != ".json") {
            continue;
        }

        // オブジェクト名に日本語が含まれても壊れないよう UTF-8 で取り出す
        const std::u8string stemUtf8 = entry.path().stem().u8string();
        const std::string stem(stemUtf8.begin(), stemUtf8.end());

        SavedColliderFile file{};
        if (!ParseColliderFileName(stem, objectName, file.type, file.index)) {
            continue;
        }
        file.name = stem;
        found.push_back(file);
    }

    std::sort(found.begin(), found.end(), [](const SavedColliderFile &a, const SavedColliderFile &b) {
        return a.index != b.index ? a.index < b.index : a.name < b.name;
    });
    return found;
}

/// <summary>
/// 形状種別からコライダーの実体を作る
/// </summary>
/// <param name="type">形状種別</param>
/// <returns>std::unique_ptr&lt;ColliderBase&gt;: 生成したコライダー（未知の種別なら nullptr）</returns>
std::unique_ptr<ColliderBase> CreateColliderOfType(ColliderType type) {
    switch (type) {
    case ColliderType::Sphere:
        return std::make_unique<SphereCollider>();
    case ColliderType::AABB:
        return std::make_unique<AABBCollider>();
    case ColliderType::OBB:
        return std::make_unique<OBBCollider>();
    case ColliderType::Cylinder:
        return std::make_unique<CylinderCollider>();
    case ColliderType::Mesh:
        return std::make_unique<MeshCollider>();
    }
    return nullptr;
}
} // namespace

// コライダーの設定は jsons/Collider/<保存名(dataName_)>_<種別>Collider_<連番>.json だけに置く。
// 同じ名前で作った物（enemy, enemy_0 …）は同じコライダー設定を共有する。
// 以前はオブジェクトJSONにも同じ設定を書いていて、両者が食い違うとどちらが効くのか
// 分からなくなっていたため、保存場所を個別JSONへ一本化した
void BaseObject::SaveColliders() {
    // 旧形式のキーが残っていたら消す（保存場所が二重になるのを防ぐ）
    if (objectData_) {
        objectData_->Remove("colliderCount");
        objectData_->RemoveByPrefix("collider_");
    }

    std::vector<std::string> savedNames;
    savedNames.reserve(colliders_.size());
    for (auto &collider : colliders_) {
        if (!collider) {
            continue;
        }
        collider->SetOwnerName(objectName_);
        collider->SaveToJson();
        savedNames.push_back(collider->GetName());
    }

    // GUIで削除したコライダーのJSONを消す。
    // 残しておくと、次に読み込んだときに復活してしまう
    for (const SavedColliderFile &file : ListSavedColliderFiles(dataName_)) {
        if (std::find(savedNames.begin(), savedNames.end(), file.name) == savedNames.end()) {
            DataHandler("Collider", file.name).DeleteJson(file.name);
        }
    }
}

void BaseObject::LoadColliders() {
    // 既存のコライダーをクリア（登録解除後、unique_ptr が自動解放）
    for (auto &collider : colliders_) {
        if (collider) {
            CollisionManager::GetInstance()->Unregister(collider.get());
        }
    }
    colliders_.clear();

    const std::vector<SavedColliderFile> savedFiles = ListSavedColliderFiles(dataName_);
    if (savedFiles.empty()) {
        // 個別JSONがまだ無いなら、旧形式で保存された内容を移し替える
        MigrateLegacyColliders();
        return;
    }

    for (const SavedColliderFile &file : savedFiles) {
        AttachColliderFromJson(file.name, file.type);
    }
}

ColliderBase *BaseObject::AttachColliderFromJson(const std::string &colliderName, ColliderType type) {
    std::unique_ptr<ColliderBase> colliderOwner = CreateColliderOfType(type);
    if (!colliderOwner) {
        return nullptr;
    }

    ColliderBase *collider = colliderOwner.get();
    collider->SetName(colliderName);
    collider->SetOwnerName(objectName_);

    // 位置と回転の取得関数を設定
    collider->SetPositionGetter([this]() { return this->GetWorldPosition(); });
    collider->SetRotationGetter([this]() { return this->GetWorldRotation(); });

    if (auto *mesh = dynamic_cast<MeshCollider *>(collider)) {
        // 三角形データは保存していないので、オブジェクトのモデルから組み直す
        mesh->SetMatrixGetter([this]() { return this->GetWorldMatrix(); });
        mesh->SetSourceModelPath(modelPath_);
        if (obj3d_) {
            mesh->BuildFromModel(obj3d_->GetModel());
        }
    }

    // 登録より前に保存値を反映する（保存されたタグで CollisionManager に登録されるようにする）
    collider->LoadFromJson();

    colliders_.push_back(std::move(colliderOwner));
    CollisionManager::GetInstance()->Register(collider);
    return collider;
}

void BaseObject::MigrateLegacyColliders() {
    if (!objectData_) {
        return;
    }

    const int colliderCount = objectData_->Load<int>("colliderCount", 0);
    if (colliderCount <= 0) {
        return;
    }

    for (int i = 0; i < colliderCount; ++i) {
        const std::string prefix = "collider_" + std::to_string(i) + "_";
        const ColliderType type = static_cast<ColliderType>(objectData_->Load<int>(prefix + "type", 0));

        std::unique_ptr<ColliderBase> colliderOwner = CreateColliderOfType(type);
        if (!colliderOwner) {
            continue;
        }
        ColliderBase *collider = colliderOwner.get();

        // 型別の詳細情報
        if (auto *sphere = dynamic_cast<SphereCollider *>(collider)) {
            sphere->SetRadius(objectData_->Load<float>(prefix + "radius", 1.0f));
            sphere->SetOffset(objectData_->Load<Vector3>(prefix + "offset", {0.0f, 0.0f, 0.0f}));
        } else if (auto *aabb = dynamic_cast<AABBCollider *>(collider)) {
            aabb->SetSize(objectData_->Load<Vector3>(prefix + "size", {1.0f, 1.0f, 1.0f}));
            aabb->SetOffset(objectData_->Load<Vector3>(prefix + "offset", {0.0f, 0.0f, 0.0f}));
        } else if (auto *obb = dynamic_cast<OBBCollider *>(collider)) {
            obb->SetSize(objectData_->Load<Vector3>(prefix + "size", {1.0f, 1.0f, 1.0f}));
            obb->SetRotationOffset(objectData_->Load<Vector3>(prefix + "rotationOffset", {0.0f, 0.0f, 0.0f}));
            obb->SetPositionOffSet(objectData_->Load<Vector3>(prefix + "scaleOffset", {0.0f, 0.0f, 0.0f}));
        } else if (auto *cyl = dynamic_cast<CylinderCollider *>(collider)) {
            cyl->SetRadius(objectData_->Load<float>(prefix + "radius", 30.0f));
            cyl->SetHeight(objectData_->Load<float>(prefix + "height", 100.0f));
            cyl->SetInward(objectData_->Load<bool>(prefix + "inward", true));
        } else if (auto *mesh = dynamic_cast<MeshCollider *>(collider)) {
            // メッシュ形状（三角形データ）は保存されていないので、モデルから再構築する
            mesh->SetSourceModelPath(objectData_->Load<std::string>(prefix + "sourceModelPath", modelPath_));
            mesh->SetWireframeVisible(objectData_->Load<bool>(prefix + "wireframeVisible", true));
            mesh->SetMatrixGetter([this]() { return this->GetWorldMatrix(); });
            if (obj3d_) {
                mesh->BuildFromModel(obj3d_->GetModel());
            }
        }

        // 共通情報。名前は新しい規則（<オブジェクト名>_<種別>Collider_<連番>）に付け替える
        collider->SetName(MakeColliderName(type));
        collider->SetOwnerName(objectName_);
        collider->SetTag(objectData_->Load<std::string>(prefix + "tag", "None"));
        collider->SetEnabled(objectData_->Load<bool>(prefix + "isEnabled", true));
        collider->SetVisible(objectData_->Load<bool>(prefix + "isVisible", true));

        const auto maskList = objectData_->Load<std::vector<std::string>>(
            prefix + "collisionMask", std::vector<std::string>());
        for (const auto &maskTag : maskList) {
            collider->AddCollisionMask(maskTag);
        }

        // 位置と回転の取得関数を設定
        collider->SetPositionGetter([this]() { return this->GetWorldPosition(); });
        collider->SetRotationGetter([this]() { return this->GetWorldRotation(); });

        // 個別JSONへ書き出す。以降はこちらだけが読まれる
        collider->SaveToJson();

        // 連番の無い旧ファイル名で保存されていた分は消す（設定が混在する原因だった）
        const std::string legacyName = objectData_->Load<std::string>(prefix + "name", "");
        if (!legacyName.empty() && legacyName != collider->GetName()) {
            DataHandler("Collider", legacyName).DeleteJson(legacyName);
        }

        colliders_.push_back(std::move(colliderOwner));
        CollisionManager::GetInstance()->Register(collider);
    }

    // 移行が済んだので旧キーを落とす
    objectData_->Remove("colliderCount");
    objectData_->RemoveByPrefix("collider_");
    objectData_->Flush();
}

void BaseObject::AnimaSaveToJson() {
    /* if (!AnimaDatas_) {
         return;
     }
     AnimaDatas_->Save<bool>("Loop");*/
}

void BaseObject::AnimaLoadFromJson() {
    /* AnimaDatas_ = std::make_unique<DataHandler>("Animation", dataName_);
     isLoop_ = AnimaDatas_->Load<bool>("Loop", false);*/
}

} // namespace Hagine
