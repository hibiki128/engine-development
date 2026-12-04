#pragma once
#include <cstdint>
#include <string>
#include <utility>

namespace Hagine {

/// <summary>
/// 今どのカメラの絵を描いているか（0 = メインのシーン描画、1〜4 = カメラビュー窓、5〜8 = 描画テクスチャのカメラ）。
///
/// オブジェクトの変換行列・ライトのカメラ位置・スカイボックスの行列はアップロード用の
/// 定数バッファ1つに毎回書いてから描いている。同じフレームに別のカメラでもう一度描くと、
/// GPU が実行する時点では後から書いた値しか残らず、どちらの絵も同じになってしまう。
/// そこで描く側はこの番号ごとに別の定数バッファを使う。
/// </summary>
class RenderView
{
  public:
    static constexpr int kSceneViewCount = 4;                                  ///< カメラビュー窓の数
    static constexpr int kRenderTextureViewCount = 4;                          ///< 描画テクスチャのカメラの数（1フレームあたり）
    static constexpr int kFirstRenderTextureView = 1 + kSceneViewCount;        ///< 描画テクスチャのカメラの最初の番号
    static constexpr int kMaxViews = kFirstRenderTextureView + kRenderTextureViewCount; ///< メイン＋カメラビュー窓＋描画テクスチャ

    /// <summary>今描いているビューの番号</summary>
    static int Current() { return current_; }

    /// <summary>カメラビュー窓の描画中か（メインではない）</summary>
    static bool IsExtra() { return current_ != 0; }

    /// <summary>描くビューを切り替える（描き終わったら 0 に戻すこと）</summary>
    static void SetCurrent(int index) { current_ = (index >= 0 && index < kMaxViews) ? index : 0; }

    /// <summary>
    /// メイン以外のカメラで描いているものが1つでもあるか。GPU パーティクルはメインのカメラの視界で
    /// 描く粒を間引いているので、ある間は間引きを止める（別のカメラから見えなくなるため）
    /// </summary>
    static bool IsExtraViewsActive() { return extraViewsActive_ || renderTextureViewsActive_; }
    static void SetExtraViewsActive(bool active) { extraViewsActive_ = active; }

    /// <summary>描画テクスチャのカメラで描いているか</summary>
    static void SetRenderTextureViewsActive(bool active) { renderTextureViewsActive_ = active; }

    /// <summary>
    /// カメラビュー窓で使う「全面が一番奥」の深度（SRV番号）。ソフトパーティクルの深度の代わりに渡し、
    /// メインの画面の深度で粒が削られないようにする（0 なら未作成）
    /// </summary>
    static uint32_t GetFarDepthSrvIndex() { return farDepthSrvIndex_; }
    static void SetFarDepthSrvIndex(uint32_t index) { farDepthSrvIndex_ = index; }

    /// <summary>今描いているカメラの名前（空ならカメラで絞らない）</summary>
    static const std::string &CurrentCamera() { return currentCamera_; }

    /// <summary>今のビューで映さないテクスチャ（これを使う物を描かない。空なら絞らない）</summary>
    static const std::string &ExcludedTexture() { return excludedTexture_; }

    /// <summary>
    /// 描くカメラと映さないテクスチャを切り替え、抜けるときに元へ戻す
    /// </summary>
    class CameraFilterScope
    {
      public:
        explicit CameraFilterScope(const std::string &cameraName, const std::string &excludedTexture = std::string())
            : previousCamera_(std::move(currentCamera_)), previousTexture_(std::move(excludedTexture_))
        {
            currentCamera_ = cameraName;
            excludedTexture_ = excludedTexture;
        }
        ~CameraFilterScope()
        {
            currentCamera_ = std::move(previousCamera_);
            excludedTexture_ = std::move(previousTexture_);
        }
        CameraFilterScope(const CameraFilterScope &) = delete;
        CameraFilterScope &operator=(const CameraFilterScope &) = delete;

      private:
        std::string previousCamera_;  // 切り替える前のカメラ
        std::string previousTexture_; // 切り替える前の映さないテクスチャ
    };

  private:
    static inline int current_ = 0;
    static inline bool extraViewsActive_ = false;
    static inline bool renderTextureViewsActive_ = false;
    static inline uint32_t farDepthSrvIndex_ = 0;
    static inline std::string currentCamera_;   // 今描いているカメラ
    static inline std::string excludedTexture_; // 映さないテクスチャ
};

} // namespace Hagine
