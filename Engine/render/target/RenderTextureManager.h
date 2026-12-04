#pragma once
#include "RenderTexture.h"
#include <memory>
#include <string>
#include <vector>

namespace Hagine {
class SpriteEffect;

/// <summary>
/// 描画テクスチャの一覧と毎フレームの描画をまとめる
/// </summary>
class RenderTextureManager
{
  public:
    /// <summary>
    /// インスタンスを取得
    /// </summary>
    static RenderTextureManager *GetInstance();

    /// <summary>
    /// 描画テクスチャを作る（同じ名前があればそれを返す）
    /// </summary>
    /// <param name="name">名前</param>
    /// <param name="width">幅</param>
    /// <param name="height">高さ</param>
    /// <returns>RenderTexture*: 作ったもの</returns>
    RenderTexture *Create(const std::string &name, uint32_t width = 512, uint32_t height = 512);

    /// <summary>
    /// 名前で探す
    /// </summary>
    /// <param name="name">名前</param>
    /// <returns>RenderTexture*: 無ければ nullptr</returns>
    RenderTexture *Find(const std::string &name);

    /// <summary>
    /// 描画テクスチャを消す
    /// </summary>
    /// <param name="name">名前</param>
    void Remove(const std::string &name);

    /// <summary>
    /// 名前を変える
    /// </summary>
    /// <param name="from">今の名前</param>
    /// <param name="to">新しい名前</param>
    /// <returns>bool: 変えられたら true（空・重複なら false）</returns>
    bool Rename(const std::string &from, const std::string &to);

    /// <summary>
    /// 全部消す（シーンの切り替え時）
    /// </summary>
    void Clear();

    /// <summary>
    /// 名前の一覧（作った順）
    /// </summary>
    std::vector<std::string> GetNames() const;

    /// <summary>
    /// 全部描く。影の後・メインのシーン描画の前に呼ぶ
    /// </summary>
    /// <param name="mainViewProjection">メインのカメラ</param>
    void RenderAll(const ViewProjection &mainViewProjection);

    /// <summary>
    /// スプライトのポストエフェクトを毎フレームの描画に加える（SpriteEffect から呼ぶ）
    /// </summary>
    /// <param name="pEffect">対象</param>
    void AddSpriteEffect(SpriteEffect *pEffect);

    /// <summary>
    /// スプライトのポストエフェクトを毎フレームの描画から外す（SpriteEffect から呼ぶ）
    /// </summary>
    /// <param name="pEffect">対象</param>
    void RemoveSpriteEffect(SpriteEffect *pEffect);

    /// <summary>
    /// GPU が使い終わるまで預かる（終了処理の後はすぐ手放す）
    /// </summary>
    template <typename T>
    void Retire(std::unique_ptr<T> object)
    {
        if (object && !finalized_)
        {
            retired_.push_back({std::shared_ptr<void>(std::move(object)), kRetireFrames});
        }
    }

    /// <summary>
    /// GPU が使い終わるまで預かる（終了処理の後はすぐ手放す）
    /// </summary>
    template <typename T>
    void Retire(Microsoft::WRL::ComPtr<T> object)
    {
        if (object && !finalized_)
        {
            T *pRaw = object.Detach();
            retired_.push_back({std::shared_ptr<void>(pRaw, [](void *p) { static_cast<T *>(p)->Release(); }), kRetireFrames});
        }
    }

    /// <summary>
    /// シーンファイル用に書き出す
    /// </summary>
    json ToJson() const;

    /// <summary>
    /// シーンファイルから作る（書いてある物は作り直す。それ以外は残す）
    /// </summary>
    /// <param name="source">ToJson で作った配列</param>
    /// <returns>int: 作った数</returns>
    int FromJson(const json &source);

    /// <summary>
    /// 終了処理（預かっている物も含めて全部手放す）
    /// </summary>
    void Finalize();

#ifdef USE_IMGUI
    /// <summary>
    /// エディタの窓の中身
    /// </summary>
    void DrawEditor();
#endif // USE_IMGUI

  private:
    RenderTextureManager() = default;
    ~RenderTextureManager() = default;
    RenderTextureManager(const RenderTextureManager &) = delete;
    RenderTextureManager &operator=(const RenderTextureManager &) = delete;

    /// <summary>
    /// 預かり物の待ち時間を進め、終わった物を手放す
    /// </summary>
    void TickRetired();

#ifdef USE_IMGUI
    void DrawList();
    void DrawDetails(RenderTexture &target);
    void DrawPreview(RenderTexture &target);
    void DrawSprites(RenderTexture &target);
#endif // USE_IMGUI

    /// <summary>
    /// 預かり物
    /// </summary>
    struct RetiredEntry
    {
        std::shared_ptr<void> object; // 手放すまで持っておく物
        int framesLeft = 0;           // 残りフレーム
    };

    static constexpr int kRetireFrames = 4; // 預かるフレーム数（フレームの重なりより長く）

    std::vector<RetiredEntry> retired_;                    // 預かり物（描画テクスチャより後に破棄されるよう先に置く）
    std::vector<std::unique_ptr<RenderTexture>> targets_; // 描画テクスチャ（作った順）
    std::vector<SpriteEffect *> spriteEffects_;            // スプライトのポストエフェクト（所有はスプライト）
    bool warnedViewShortage_ = false;                      // カメラの枠が足りない旨を出したか
    bool finalized_ = false;                               // 終了処理を済ませたか

#ifdef USE_IMGUI
    std::string selected_;               // 選択中の描画テクスチャ
    std::string selectedSprite_;         // 選択中のスプライト
    std::string newName_ = "Screen";     // 追加するときの名前
    int newSize_[2] = {512, 512};        // 追加するときの大きさ
    int editSize_[2] = {0, 0};           // 大きさの入力欄
    std::string renameBuffer_;           // 名前の入力欄
    Vector4 editClearColor_{};           // 背景色の入力欄
    bool clearColorEditing_ = false;     // 背景色を触っている途中か
    bool draggingSprite_ = false;        // プレビュー上でスプライトを掴んでいるか
#endif // USE_IMGUI
};

} // namespace Hagine
