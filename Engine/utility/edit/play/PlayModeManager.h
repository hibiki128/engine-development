#pragma once
#ifdef USE_IMGUI
#include "nlohmann/json.hpp"
#include <string>

namespace Hagine {

/// <summary>
/// エディタの再生・一時停止・停止を管理し、停止で再生前の状態へ戻すクラス（既定は再生中）
/// </summary>
class PlayModeManager
{
  public:
    /// <summary>
    /// 再生状態
    /// </summary>
    enum class State
    {
        Playing, // ゲームロジックが動いている（既定）
        Paused,  // ゲームロジックだけ止まっている
        Editing, // 停止中
    };

    /// <summary>
    /// インスタンスを取得
    /// </summary>
    static PlayModeManager *GetInstance()
    {
        static PlayModeManager instance;
        return &instance;
    }

    /// <summary>
    /// ゲームロジックを更新してよいか（コマ送りのフレームも true）
    /// </summary>
    bool ShouldUpdateGame() const { return state_ == State::Playing || stepRequested_; }

    /// <summary>
    /// コマ送りの1フレームを消費（フレームの最後に呼ぶ）
    /// </summary>
    void EndFrame();

    /// <summary>
    /// 再生を開始（停止中からは今の状態を控えてから動かす）
    /// </summary>
    void Play();

    /// <summary>
    /// 一時停止
    /// </summary>
    void Pause();

    /// <summary>
    /// 1フレームだけ進める
    /// </summary>
    void StepOnce();

    /// <summary>
    /// 確認を出してから停止
    /// </summary>
    void RequestStop();

    /// <summary>
    /// 停止して再生前の状態へ戻す
    /// </summary>
    void Stop();

    /// <summary>
    /// 今の状態を再生前の状態として控える
    /// </summary>
    void CaptureBaseline();

    /// <summary>
    /// 控えた状態を捨てて再生中へ戻す（シーンの切り替え時に呼ぶ）
    /// </summary>
    void OnSceneChanged();

    /// <summary>
    /// 今の再生状態を取得
    /// </summary>
    State GetState() const { return state_; }

    /// <summary>
    /// 再生中か（一時停止は含まない）
    /// </summary>
    bool IsPlaying() const { return state_ == State::Playing; }

    /// <summary>
    /// 再生・一時停止・コマ送り・停止のツールバーを描画
    /// </summary>
    void DrawToolbar();

  private:
    PlayModeManager() = default;
    ~PlayModeManager() = default;
    PlayModeManager(const PlayModeManager &) = delete;
    PlayModeManager &operator=(const PlayModeManager &) = delete;

    /// <summary>
    /// 控えた状態を適用
    /// </summary>
    void RestoreBaseline();

    State state_ = State::Playing; // 再生状態
    bool stepRequested_ = false;   // このフレームだけ更新するか

    // 再生前の状態
    nlohmann::json objectBaseline_; // 配置オブジェクト（コライダー込み）
    nlohmann::json spriteBaseline_; // スプライト
    nlohmann::json lightBaseline_;  // 光源
    nlohmann::json groupBaseline_;  // オブジェクトグループ
    nlohmann::json eventBaseline_;  // イベントの範囲
    bool hasBaseline_ = false;      // 控えたか
};
} // namespace Hagine
#endif // USE_IMGUI
