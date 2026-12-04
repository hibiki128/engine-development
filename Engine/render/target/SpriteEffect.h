#pragma once
#include "RenderTexture.h"
#include <memory>

namespace Hagine {
class Sprite;

/// <summary>
/// スプライト1枚に掛けるポストエフェクト（元の画像を描画先へ描いてエフェクトを通し、結果をスプライトに貼る）
/// </summary>
class SpriteEffect
{
  public:
    static constexpr float kMinScale = 0.25f; // 解像度の倍率の下限
    static constexpr float kMaxScale = 4.0f;  // 解像度の倍率の上限

    /// <summary>
    /// コンストラクタ
    /// </summary>
    /// <param name="pOwner">エフェクトを掛けるスプライト</param>
    explicit SpriteEffect(Sprite *pOwner);

    /// <summary>
    /// デストラクタ（描画の一覧から外す）
    /// </summary>
    ~SpriteEffect();

    SpriteEffect(const SpriteEffect &) = delete;
    SpriteEffect &operator=(const SpriteEffect &) = delete;

    /// <summary>
    /// 元の画像を描いてポストエフェクトを掛ける（RenderTextureManager から呼ぶ）
    /// </summary>
    /// <param name="mainViewProjection">メインのカメラ</param>
    void Render(const ViewProjection &mainViewProjection);

    /// <summary>
    /// 描いた結果があるか
    /// </summary>
    bool HasResult() const { return target_->HasRendered(); }

    /// <summary>
    /// 描いた結果の SRV 番号
    /// </summary>
    uint32_t GetResultSrvIndex() const { return target_->GetResultSrvIndex(); }

    /// <summary>
    /// スプライトが描かれた印を付ける（Sprite::Draw から呼ぶ）
    /// </summary>
    void MarkUsed() { used_ = true; }

    /// <summary>
    /// ポストエフェクト（AddEffect / GetEffectParams で操作）
    /// </summary>
    OffScreen *GetOffScreen() { return target_->GetOffScreen(); }

    /// <summary>
    /// 解像度の倍率（元の画像の大きさに掛ける）
    /// </summary>
    float GetResolutionScale() const { return resolutionScale_; }

    /// <summary>
    /// 解像度の倍率を設定（次に描くときに描画先を作り直す）
    /// </summary>
    /// <param name="scale">倍率</param>
    void SetResolutionScale(float scale);

    /// <summary>
    /// 倍率とエフェクトを JSON にする
    /// </summary>
    json ToJson() const;

    /// <summary>
    /// JSON から倍率とエフェクトを戻す
    /// </summary>
    /// <param name="source">ToJson で作った JSON</param>
    void FromJson(const json &source);

  private:
    /// <summary>
    /// 描画先の大きさを元の画像と倍率に合わせる
    /// </summary>
    void FitSize();

    Sprite *pOwner_ = nullptr;               // エフェクトを掛けるスプライト
    std::unique_ptr<RenderTexture> target_;  // 描画先とポストエフェクト
    RenderTextureSprite *pSource_ = nullptr; // 元の画像を描くスプライト
    float resolutionScale_ = 1.0f;           // 解像度の倍率
    bool used_ = false;                      // 前に描いてからスプライトが描かれたか
};

} // namespace Hagine
