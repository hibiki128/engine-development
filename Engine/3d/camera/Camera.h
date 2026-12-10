#pragma once
#include "camera/projection/ViewProjection.h"
#include "math/Easing.h"
#include "type/Quaternion.h"
#include "type/Vector3.h"
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <vector>

namespace Hagine {
class WorldTransform;

/// <summary>
/// カメラワークの1区間
/// </summary>
struct CameraWorkKey
{
    Vector3 position{};                        // 目標位置
    Vector3 rotation{};                        // 目標の向き（オイラー角・ラジアン）
    float duration = 1.0f;                     // 移動にかける時間(秒)
    float wait = 0.0f;                         // 到着後の待ち時間(秒)
    EasingType easing = EasingType::InOutSine; // 補間のしかた
    bool lookAtTarget = false;                 // rotation の代わりに注視点(SetTarget)を向くか
};

/// <summary>
/// ViewProjection を内包し、位置・向き・画角・カメラワーク・揺れ・補間を扱うカメラ
/// </summary>
class Camera
{
  public:
    /// ===================================================
    /// public method
    /// ===================================================

    Camera() = default;
    ~Camera() = default;

    /// <summary>
    /// 初期化
    /// </summary>
    /// <param name="name">カメラ名</param>
    void Initialize(const std::string &name = "Camera");

    /// <summary>
    /// 更新（カメラワーク・シェイクを進めて行列を作り直し）
    /// </summary>
    void Update();

    /// <summary>
    /// ImGui の編集UIを表示
    /// </summary>
    void DrawImGui();

    /// <summary>
    /// 専用ウィンドウで編集UIを表示
    /// </summary>
    void ShowDebugWindow();

    /// ===================================================
    /// 位置・向き
    /// ===================================================

    /// <summary>
    /// 位置を設定（行列も即時に作り直し）
    /// </summary>
    void SetPosition(const Vector3 &position);

    /// <summary>
    /// 位置を取得
    /// </summary>
    const Vector3 &GetPosition() const { return position_; }

    /// <summary>
    /// 向きをオイラー角(ラジアン)で設定
    /// </summary>
    void SetRotation(const Vector3 &eulerRadians);

    /// <summary>
    /// 向きをオイラー角(ラジアン)で取得
    /// </summary>
    const Vector3 &GetRotation() const { return rotation_; }

    /// <summary>
    /// 向きをクォータニオンで設定（以降クォータニオン運用）
    /// </summary>
    void SetQuaternion(const Quaternion &rotation);

    /// <summary>
    /// 向きをクォータニオンで取得（クォータニオン運用中の生値）
    /// </summary>
    const Quaternion &GetQuaternion() const { return quaternion_; }

    /// <summary>
    /// 今の向きをクォータニオンで取得（オイラー角運用でも変換して返す）
    /// </summary>
    /// <returns>Quaternion: 現在の向き</returns>
    Quaternion GetRotationQuaternion() const;

    /// <summary>
    /// ワールド座標の分だけ移動
    /// </summary>
    void Translate(const Vector3 &worldDelta);

    /// <summary>
    /// カメラ基準（右/上/前）で移動（前進は z が正）
    /// </summary>
    void MoveLocal(const Vector3 &localDelta);

    /// <summary>
    /// 指定座標を1回だけ向く（向き続ける場合は SetTarget）
    /// </summary>
    /// <param name="target">注視するワールド座標</param>
    void LookAt(const Vector3 &target);

    /// <summary>
    /// 注視点を設定（設定中は Update のたびにその点を向く）
    /// </summary>
    /// <param name="target">注視するワールド座標</param>
    void SetTarget(const Vector3 &target);

    /// <summary>
    /// 追従する注視対象を設定（nullptr で解除）
    /// </summary>
    /// <param name="pTarget">注視対象のワールド変換</param>
    void SetTargetTransform(const WorldTransform *pTarget) { pTargetTransform_ = pTarget; }

    /// <summary>
    /// 注視を解除
    /// </summary>
    void ClearTarget();

    /// <summary>
    /// 注視点か注視対象を設定中か
    /// </summary>
    bool HasTarget() const { return hasTarget_ || pTargetTransform_ != nullptr; }

    /// <summary>
    /// 中心の周りを回る位置へ移動して中心を向く（周回カメラ）
    /// </summary>
    /// <param name="center">中心のワールド座標</param>
    /// <param name="yaw">水平角(ラジアン)</param>
    /// <param name="pitch">仰角(ラジアン。正で見下ろし)</param>
    /// <param name="distance">中心からの距離</param>
    void Orbit(const Vector3 &center, float yaw, float pitch, float distance);

    /// <summary>
    /// カメラの前方向（ワールド）を取得
    /// </summary>
    Vector3 GetForward() const;

    /// <summary>
    /// カメラの右方向（ワールド）を取得
    /// </summary>
    Vector3 GetRight() const;

    /// <summary>
    /// カメラの上方向（ワールド）を取得
    /// </summary>
    Vector3 GetUp() const;

    /// ===================================================
    /// レンズ
    /// ===================================================

    /// <summary>
    /// 垂直画角を度で設定
    /// </summary>
    void SetFovYDegrees(float degrees);

    /// <summary>
    /// 垂直画角を度で取得
    /// </summary>
    float GetFovYDegrees() const;

    /// <summary>
    /// 近面・遠面のクリップ距離を設定
    /// </summary>
    void SetClipRange(float nearZ, float farZ);

    /// <summary>
    /// アスペクト比を設定（既定は画面の仮想解像度から算出）
    /// </summary>
    void SetAspectRatio(float aspectRatio);

    /// ===================================================
    /// カメラワーク
    /// ===================================================

    /// <summary>
    /// 今の位置・向きから指定の位置・向きへイージング移動
    /// </summary>
    /// <param name="position">目標位置</param>
    /// <param name="eulerRadians">目標の向き(オイラー角・ラジアン)</param>
    /// <param name="duration">かける時間(秒)</param>
    /// <param name="easing">補間のしかた</param>
    void EaseTo(const Vector3 &position, const Vector3 &eulerRadians,
                float duration, EasingType easing = EasingType::InOutSine);

    /// <summary>
    /// キーを順に辿るカメラワークを再生（今の位置が開始点）
    /// </summary>
    /// <param name="keys">辿る区間の列</param>
    /// <param name="loop">最後まで再生したら先頭へ戻るか</param>
    void PlayCameraWork(const std::vector<CameraWorkKey> &keys, bool loop = false);

    /// <summary>
    /// カメラワークをその場で停止
    /// </summary>
    void StopCameraWork();

    /// <summary>
    /// カメラワーク（EaseTo を含む）を再生中か
    /// </summary>
    bool IsCameraWorkPlaying() const { return workPlaying_; }

    /// <summary>
    /// 位置にランダムなオフセットを乗せて揺らす（衝撃演出用）
    /// </summary>
    /// <param name="duration">揺れる時間(秒)</param>
    /// <param name="strength">揺れ幅（ワールド単位）</param>
    void Shake(float duration, float strength);

    /// <summary>
    /// 画面の揺れ全体の倍率を設定（0で揺らさない。Shake と SetExternalOffset の両方に適用）
    /// </summary>
    static void SetShakeScale(float scale);
    static float GetShakeScale();

    /// <summary>
    /// 揺れを即時に停止
    /// </summary>
    void StopShake();

    /// <summary>
    /// 外部の演出（画面揺れなど）による一時的なずれを設定（効かせる間は毎フレーム呼ぶ）
    /// </summary>
    /// <param name="positionOffset">ビュー空間での位置のずれ</param>
    /// <param name="pitchOffset">ビュー空間での傾き(ラジアン)</param>
    void SetExternalOffset(const Vector3 &positionOffset, float pitchOffset = 0.0f);

    /// ===================================================
    /// カメラ同士の合成（切り替え演出）
    /// ===================================================

    /// <summary>
    /// 他のカメラの位置・向き・レンズをコピー
    /// </summary>
    void CopyStateFrom(const Camera &other);

    /// <summary>
    /// 2つのカメラの間を補間して自分に反映（0で from、1で to）
    /// </summary>
    /// <param name="from">開始カメラ</param>
    /// <param name="to">終了カメラ</param>
    /// <param name="t">補間係数[0,1]</param>
    void BlendFrom(const Camera &from, const Camera &to, float t);

    /// ===================================================
    /// 保存・読み込み
    /// ===================================================

    /// <summary>
    /// 現在の位置・向き・レンズを保存（名前省略時はシーンファイル、指定時は jsons/Camera/シーン名/名前.json）
    /// </summary>
    /// <param name="jsonName">構図の保存名</param>
    void Save(const std::string &jsonName = {}) const;

    /// <summary>
    /// 保存済みの位置・向き・レンズを読み込み（名前省略時はシーンファイル、指定時は jsons/Camera/シーン名/名前.json）
    /// </summary>
    /// <param name="jsonName">構図の保存名</param>
    void Load(const std::string &jsonName = {});

    /// <summary>
    /// 保存済みの構図の位置・向きへイージング移動
    /// </summary>
    /// <param name="jsonName">構図の保存名</param>
    /// <param name="duration">かける時間(秒)</param>
    /// <param name="easing">補間のしかた</param>
    void EaseToSaved(const std::string &jsonName, float duration, EasingType easing = EasingType::InOutSine);

    /// <summary>
    /// 位置・向き・レンズを JSON に変換
    /// </summary>
    nlohmann::json ToJson() const;

    /// <summary>
    /// ToJson の結果から位置・向き・レンズを復元
    /// </summary>
    void FromJson(const nlohmann::json &state);

    /// ===================================================
    /// Getter / Setter
    /// ===================================================

    /// <summary>
    /// 描画系へ渡すビュープロジェクションを取得
    /// </summary>
    ViewProjection &GetViewProjection() { return viewProjection_; }
    const ViewProjection &GetViewProjection() const { return viewProjection_; }

    const std::string &GetName() const { return name_; }
    void SetName(const std::string &name) { name_ = name; }

    /// <summary>
    /// シーンファイルへ保存するかを設定
    /// </summary>
    void SetShouldSave(bool shouldSave) { shouldSave_ = shouldSave; }
    bool GetShouldSave() const { return shouldSave_; }

  private:
    /// ===================================================
    /// private method
    /// ===================================================

    /// <summary>
    /// カメラワークを1フレーム分進める
    /// </summary>
    void UpdateCameraWork(float deltaTime);

    /// <summary>
    /// シェイクを1フレーム分進める
    /// </summary>
    void UpdateShake(float deltaTime);

    /// <summary>
    /// 注視対象がいれば向きを合わせる
    /// </summary>
    void UpdateLookAt();

    /// <summary>
    /// 位置・向きから行列を作り直して ViewProjection へ反映
    /// </summary>
    void ApplyToViewProjection();

    /// <summary>
    /// 指定座標を向くオイラー角を算出
    /// </summary>
    Vector3 CalcLookAtRotation(const Vector3 &target) const;

  private:
    /// ===================================================
    /// private variables
    /// ===================================================

    std::string name_ = "Camera"; // カメラ名
    bool shouldSave_ = true;      // シーンファイルへ保存するか

    ViewProjection viewProjection_; // 描画系へ渡す行列と定数バッファ

    Vector3 position_ = {0.0f, 0.0f, -10.0f};                    // 位置
    Vector3 rotation_ = {0.0f, 0.0f, 0.0f};                      // 向き（オイラー角・ラジアン）
    Quaternion quaternion_ = Quaternion::IdentityQuaternion();   // 向き（クォータニオン）
    bool useQuaternion_ = false;                                 // クォータニオンで向きを決めるか

    // 注視
    bool hasTarget_ = false;                            // 注視点を使うか
    Vector3 target_{};                                  // 注視点（ワールド座標）
    const WorldTransform *pTargetTransform_ = nullptr;  // 追従する注視対象（target_ より優先）

    // カメラワーク
    std::vector<CameraWorkKey> workKeys_; // 再生中のキー列
    size_t workIndex_ = 0;                // 再生中のキー番号
    float workTime_ = 0.0f;               // 現在キーの経過時間
    bool workPlaying_ = false;            // 再生中か
    bool workLoop_ = false;               // ループ再生か
    bool workWaiting_ = false;            // 到着後の待ち時間中か
    Vector3 workStartPosition_{};         // 現在キーの開始位置
    Vector3 workStartRotation_{};         // 現在キーの開始の向き

    // シェイク
    float shakeTime_ = 0.0f;     // 残り時間
    float shakeDuration_ = 0.0f; // 全体時間
    float shakeStrength_ = 0.0f; // 揺れ幅
    Vector3 shakeOffset_{};      // 今フレームの揺れオフセット

    // 外部演出から毎フレーム渡されるビュー空間のずれ
    Vector3 externalOffset_{}; // 位置のずれ
    float externalPitch_ = 0.0f; // 傾き
};
} // namespace Hagine
