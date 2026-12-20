#pragma once
#include <chrono>
#include <deque>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace Hagine {

/// <summary>
/// CPU のフェーズ別の実時間を計測するプロファイラ（同名ラベルは1フレーム内で合算、表示値は指数移動平均）
/// </summary>
class CpuProfiler
{
  public:
    /// <summary>
    /// インスタンスの取得
    /// </summary>
    static CpuProfiler *GetInstance();

    /// <summary>
    /// フレーム先頭の処理（前フレームの累積を表示用へ確定）
    /// </summary>
    void BeginFrame();

    /// <summary>
    /// スコープ計測の結果を加算
    /// </summary>
    /// <param name="label">ラベル</param>
    /// <param name="ms">経過時間</param>
    void Accumulate(const char *label, double ms);

    /// <summary>
    /// フェーズ別の ImGui 表示
    /// </summary>
    void DrawImGui();

    /// <summary>
    /// 計測の有効・無効を設定
    /// </summary>
    void SetEnabled(bool e) { enabled_ = e; }

    /// <summary>
    /// 計測が有効か取得
    /// </summary>
    bool IsEnabled() const { return enabled_; }

    /// <summary>
    /// 全スコープの合計 ms を取得
    /// </summary>
    double GetMeasuredTotalMs() const { return smoothedTotalMs_; }

    /// <summary>
    /// BeginFrame 間の実フレーム時間 ms を取得
    /// </summary>
    double GetFrameWallMs() const { return smoothedWallMs_; }

    /// <summary>
    /// 区間ごとの ms を「名前 ms」の行にまとめた文字列を取得
    /// </summary>
    std::string FormatSummary() const;

    /// <summary>
    /// スコープの開始・終了を記録
    /// </summary>
    /// <param name="label">ラベル</param>
    /// <param name="begin">開始時刻</param>
    /// <param name="end">終了時刻</param>
    /// <param name="depth">入れ子の深さ</param>
    void RecordEvent(const char *label, std::chrono::high_resolution_clock::time_point begin,
                     std::chrono::high_resolution_clock::time_point end, int depth);

    /// <summary>
    /// フレームの記録の ImGui 表示
    /// </summary>
    void DrawFrameCaptureImGui();

  private:
    CpuProfiler() = default;
    ~CpuProfiler() = default;
    CpuProfiler(const CpuProfiler &) = delete;
    CpuProfiler &operator=(const CpuProfiler &) = delete;

    /// <summary>
    /// ラベルごとの計測値
    /// </summary>
    struct Sample
    {
        std::string label;          // ラベル
        double ms = 0.0;            // 当フレームの累積
        double smoothedMs = 0.0;    // 指数移動平均済みの値
        int order = 0;              // フレーム内で初めて現れた順
        bool seen = false;          // 当フレームに計測があったか
        bool seenLastFrame = false; // 前フレームに計測があったか
    };

    /// <summary>
    /// 1フレームの中の1区間
    /// </summary>
    struct Event
    {
        const char *label = nullptr; // マクロに渡した文字列リテラル
        float startMs = 0.0f;        // フレームの頭からの開始時刻
        float durationMs = 0.0f;     // かかった時間
        int depth = 0;               // 入れ子の深さ（0が一番外）
    };

    /// <summary>
    /// 記録した1フレーム
    /// </summary>
    struct FrameRecord
    {
        uint64_t index = 0;        // 通し番号
        float wallMs = 0.0f;       // フレーム全体の実時間（present 待ち込み）
        std::vector<Event> events; // 中の区間
    };

    /// <summary>
    /// 1フレーム分の区間を記録へ追加
    /// </summary>
    void FinishFrameRecord(float wallMs);

    /// <summary>
    /// 通し番号から記録を検索
    /// </summary>
    const FrameRecord *FindRecord(uint64_t index) const;

    /// <summary>
    /// 重いフレームとみなすしきい値を取得
    /// </summary>
    float GetSpikeThreshold() const;

    /// <summary>
    /// 記録をファイルへ保存
    /// </summary>
    void SaveCaptureToFile() const;

    std::vector<Sample> samples_;                         // ラベルごとの計測値
    std::unordered_map<const char *, size_t> labelIndex_; // ラベル文字列のアドレスから samples_ の番号
    std::vector<size_t> results_;                         // 表示する samples_ の番号（実行順）
    int nextOrder_ = 0;                                   // 次に現れたラベルの順番

    bool enabled_ = true; // 計測の有効フラグ

    double smoothedTotalMs_ = 0.0;                                 // 全スコープの合計（指数移動平均）
    double smoothedWallMs_ = 0.0;                                  // 実フレーム時間（指数移動平均）
    std::chrono::high_resolution_clock::time_point lastBegin_{};   // 前回の BeginFrame の時刻
    bool hasLastBegin_ = false;                                    // lastBegin_ が有効か

    static constexpr size_t kMaxRecords = 300; // 保持する直近のフレーム数
    static constexpr size_t kMaxSpikes = 30;   // 保持する重いフレーム数
    std::thread::id mainThread_{};             // 記録対象のスレッド
    std::vector<Event> currentEvents_;         // 今のフレームの区間
    std::deque<FrameRecord> records_;          // 直近のフレーム
    std::deque<FrameRecord> spikes_;           // 重かったフレーム（古い順）
    mutable std::vector<float> spikeWalls_;    // しきい値算出用の作業領域
    uint64_t frameCounter_ = 0;                // フレームの通し番号
    bool recording_ = true;                    // 記録するか
    bool frozen_ = false;                      // 一時停止（新しいフレームを追加しない）
    bool autoThreshold_ = true;                // しきい値を直近の中央値から自動で決めるか
    float manualThresholdMs_ = 25.0f;          // 手動のしきい値
    uint64_t selectedFrame_ = 0;               // 詳しく見るフレームの通し番号（0 は未選択）
    bool selectedIsSpike_ = false;             // 選んだのが重いフレームの一覧からか
};

/// <summary>
/// スコープ計測（HAGINE_CPU_PROFILE マクロ経由で使用）
/// </summary>
struct CpuProfileScope
{
    const char *pLabel_;                                // ラベル
    std::chrono::high_resolution_clock::time_point t0_; // 開始時刻
    explicit CpuProfileScope(const char *label);
    ~CpuProfileScope();
    CpuProfileScope(const CpuProfileScope &) = delete;
    CpuProfileScope &operator=(const CpuProfileScope &) = delete;
};

} // namespace Hagine

// スコープ計測マクロ（USE_IMGUI 以外では無効）
#define HAGINE_CPU_CONCAT_INNER(a, b) a##b
#define HAGINE_CPU_CONCAT(a, b) HAGINE_CPU_CONCAT_INNER(a, b)
#ifdef USE_IMGUI
#define HAGINE_CPU_PROFILE(name) ::Hagine::CpuProfileScope HAGINE_CPU_CONCAT(hagineCpuScope_, __LINE__)(name)
#else
#define HAGINE_CPU_PROFILE(name) ((void)0)
#endif
