#include "CpuProfiler.h"
#include <algorithm>
#include <format>
#ifdef USE_IMGUI
#include <cstdio>
#include <imgui.h>
#include <implot.h>
// DebugUIHelper.h は imgui.h の後に読み込み
#include "utility/debug/imgui/widget/DebugUIHelper.h"
#endif

namespace Hagine {

CpuProfiler *CpuProfiler::GetInstance()
{
    static CpuProfiler instance;
    return &instance;
}

void CpuProfiler::BeginFrame()
{
    using clock = std::chrono::high_resolution_clock;
    const clock::time_point now = clock::now();

    // 記録対象はフレームを回すスレッドのみ
    if (mainThread_ == std::thread::id())
        mainThread_ = std::this_thread::get_id();

    // ---- 実フレーム時間（BeginFrame 間隔・present 待ち込み）----
    if (hasLastBegin_)
    {
        const double wallMs = std::chrono::duration<double, std::milli>(now - lastBegin_).count();
        smoothedWallMs_ = (smoothedWallMs_ <= 0.0) ? wallMs : smoothedWallMs_ * 0.85 + wallMs * 0.15;
        FinishFrameRecord(static_cast<float>(wallMs));
    }
    currentEvents_.clear();
    lastBegin_ = now;
    hasLastBegin_ = true;

    // ---- 前フレームの累積を表示用（EMA）へ確定 ----
    double measuredTotal = 0.0;
    results_.clear();
    for (size_t i = 0; i < samples_.size(); ++i)
    {
        Sample &s = samples_[i];
        if (s.seen)
        {
            measuredTotal += s.ms;
            // 前フレームにも計測があれば指数移動平均
            s.smoothedMs = s.seenLastFrame ? s.smoothedMs * 0.85 + s.ms * 0.15 : s.ms;
            results_.push_back(i);
        }
        s.seenLastFrame = s.seen;
        s.seen = false;
        s.ms = 0.0;
    }
    // フレーム内の実行順に並べ替え
    std::sort(results_.begin(), results_.end(), [this](size_t a, size_t b) { return samples_[a].order < samples_[b].order; });

    smoothedTotalMs_ = (smoothedTotalMs_ <= 0.0) ? measuredTotal : smoothedTotalMs_ * 0.85 + measuredTotal * 0.15;

    nextOrder_ = 0;
}

void CpuProfiler::Accumulate(const char *label, double ms)
{
    if (!enabled_ || !label)
        return;

    // ラベルのアドレスから計測値を検索
    size_t index = 0;
    auto it = labelIndex_.find(label);
    if (it != labelIndex_.end())
    {
        index = it->second;
    }
    else
    {
        // 同じ文字列の別アドレスは既存の計測値へ集約
        index = samples_.size();
        for (size_t i = 0; i < samples_.size(); ++i)
        {
            if (samples_[i].label == label)
            {
                index = i;
                break;
            }
        }
        if (index == samples_.size())
        {
            samples_.push_back({});
            samples_.back().label = label;
        }
        labelIndex_.emplace(label, index);
    }

    Sample &s = samples_[index];
    if (!s.seen)
    {
        s.seen = true;
        s.order = nextOrder_++;
    }
    s.ms += ms;
}

namespace {
// 今のスコープの入れ子の深さ（スレッドごと）
thread_local int tScopeDepth = 0;
} // namespace

CpuProfileScope::CpuProfileScope(const char *label)
    : pLabel_(label), t0_(std::chrono::high_resolution_clock::now())
{
    ++tScopeDepth;
}

CpuProfileScope::~CpuProfileScope()
{
    const auto t1 = std::chrono::high_resolution_clock::now();
    --tScopeDepth;
    const double ms = std::chrono::duration<double, std::milli>(t1 - t0_).count();
    CpuProfiler *pProfiler = CpuProfiler::GetInstance();
    pProfiler->Accumulate(pLabel_, ms);
    pProfiler->RecordEvent(pLabel_, t0_, t1, tScopeDepth);
}

void CpuProfiler::RecordEvent(const char *label, std::chrono::high_resolution_clock::time_point begin,
                              std::chrono::high_resolution_clock::time_point end, int depth)
{
    if (!enabled_ || !recording_ || !hasLastBegin_ || !label || std::this_thread::get_id() != mainThread_)
        return;
    Event e;
    e.label = label;
    e.startMs = (std::max)(0.0f, std::chrono::duration<float, std::milli>(begin - lastBegin_).count());
    e.durationMs = std::chrono::duration<float, std::milli>(end - begin).count();
    e.depth = depth;
    currentEvents_.push_back(e);
}

float CpuProfiler::GetSpikeThreshold() const
{
    if (!autoThreshold_)
        return manualThresholdMs_;
    // 直近のフレームの中央値の1.5倍（下限は60fpsの予算）
    if (records_.size() < 10)
        return 1.0e9f;
    std::vector<float> &walls = spikeWalls_;
    walls.clear();
    for (const FrameRecord &r : records_)
        walls.push_back(r.wallMs);
    std::nth_element(walls.begin(), walls.begin() + walls.size() / 2, walls.end());
    return (std::max)(walls[walls.size() / 2] * 1.5f, 1000.0f / 60.0f + 2.0f);
}

void CpuProfiler::FinishFrameRecord(float wallMs)
{
    if (!recording_ || frozen_)
        return;
    const bool isSpike = wallMs > GetSpikeThreshold();

    // 最も古い記録の領域を再利用
    FrameRecord record;
    if (records_.size() >= kMaxRecords)
    {
        record = std::move(records_.front());
        records_.pop_front();
    }
    record.index = ++frameCounter_;
    record.wallMs = wallMs;
    // 外側・開始の早い順に並べ替え
    record.events.assign(currentEvents_.begin(), currentEvents_.end());
    std::sort(record.events.begin(), record.events.end(), [](const Event &a, const Event &b) {
        return a.depth != b.depth ? a.depth < b.depth : a.startMs < b.startMs;
    });

    // 重いフレームは別に保持
    if (isSpike)
    {
        spikes_.push_back(record);
        if (spikes_.size() > kMaxSpikes)
            spikes_.pop_front();
    }
    records_.push_back(std::move(record));
}

const CpuProfiler::FrameRecord *CpuProfiler::FindRecord(uint64_t index) const
{
    if (index == 0)
        return nullptr;
    const std::deque<FrameRecord> &source = selectedIsSpike_ ? spikes_ : records_;
    for (const FrameRecord &r : source)
    {
        if (r.index == index)
            return &r;
    }
    // 見つからなければもう一方の一覧を検索
    const std::deque<FrameRecord> &other = selectedIsSpike_ ? records_ : spikes_;
    for (const FrameRecord &r : other)
    {
        if (r.index == index)
            return &r;
    }
    return nullptr;
}

void CpuProfiler::DrawImGui()
{
#ifdef USE_IMGUI
    if (!ImGui::CollapsingHeader("CPU プロファイラ (フェーズ別)"))
        return;

    // ---- 計測トグル ----
    bool en = enabled_;
    ImGui::PushStyleColor(ImGuiCol_CheckMark, DebugTheme::kAccentGreen);
    if (ImGui::Checkbox("計測ON##cpuprof", &en))
        enabled_ = en;
    ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::TextDisabled("(実時間・present待ち含む全スコープ)");

    // ---- サマリー: 予算(16.67ms) との比較 ----
    const double kBudgetMs = 1000.0 / 60.0; // 60fps 予算
    const double wall = smoothedWallMs_;
    const bool over = wall > kBudgetMs + 0.1;

    ImGui::Spacing();
    ImVec4 wallColor = over ? DebugTheme::kAccentRed : DebugTheme::kAccentGreen;
    ImGui::PushStyleColor(ImGuiCol_Text, wallColor);
    ImGui::Text("フレーム %.2f ms (%.0f fps)", wall, wall > 0.0 ? 1000.0 / wall : 0.0);
    ImGui::PopStyleColor();
    ImGui::SameLine();
    ImGui::TextDisabled(" / 予算 %.2f ms", kBudgetMs);
    ImGui::SameLine();
    ImGui::Text(" / 計測合計 %.2f ms", smoothedTotalMs_);

    // ---- 履歴グラフ（計測合計 ms の推移と予算ライン）----
    static const int kHist = 240;
    static float hist[kHist] = {};
    static int histOff = 0;
    static float yMax = 20.0f;
    hist[histOff] = static_cast<float>(smoothedTotalMs_);
    histOff = (histOff + 1) % kHist;
    float curMax = static_cast<float>(smoothedTotalMs_) * 1.3f + 2.0f;
    yMax = (curMax > yMax) ? curMax : (yMax + (curMax - yMax) * 0.02f);

    ImPlot::PushStyleColor(ImPlotCol_FrameBg, ImVec4(0.08f, 0.08f, 0.10f, 1.0f));
    ImPlot::PushStyleColor(ImPlotCol_PlotBg, ImVec4(0.05f, 0.05f, 0.07f, 1.0f));
    if (ImPlot::BeginPlot("##cpuHist", ImVec2(-1, 90),
                          ImPlotFlags_NoTitle | ImPlotFlags_NoLegend | ImPlotFlags_NoInputs |
                              ImPlotFlags_NoMenus | ImPlotFlags_NoBoxSelect | ImPlotFlags_NoMouseText))
    {
        ImPlot::SetupAxes(nullptr, "ms",
                          ImPlotAxisFlags_NoTickLabels | ImPlotAxisFlags_NoTickMarks | ImPlotAxisFlags_NoGridLines,
                          ImPlotAxisFlags_None);
        ImPlot::SetupAxisLimits(ImAxis_X1, 0, kHist, ImPlotCond_Always);
        ImPlot::SetupAxisLimits(ImAxis_Y1, 0, yMax, ImPlotCond_Always);
        // 60fps 予算ライン
        double budgetX[2] = {0, kHist};
        double budgetY[2] = {kBudgetMs, kBudgetMs};
        ImPlot::SetNextLineStyle(DebugTheme::kAccentRed, 1.0f);
        ImPlot::PlotLine("budget", budgetX, budgetY, 2);
        ImPlot::SetNextLineStyle(DebugTheme::kAccentGreen, 1.5f);
        ImPlot::PlotLine("cpu", hist, kHist, 1.0, 0.0, ImPlotLineFlags_None, histOff);
        ImPlot::EndPlot();
    }
    ImPlot::PopStyleColor(2);

    // ---- フェーズ別テーブル（占有バー付き）----
    ImGui::Spacing();
    SectionHeader("[ フェーズ別 ]", DebugTheme::kAccentBlue);
    if (results_.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, DebugTheme::kTextDim);
        ImGui::TextUnformatted("（計測データなし — 計測ON かつ数フレーム経過で表示されます）");
        ImGui::PopStyleColor();
    }
    else
    {
        double maxMs = 1e-6;
        for (size_t index : results_)
        {
            if (samples_[index].smoothedMs > maxMs)
                maxMs = samples_[index].smoothedMs;
        }

        if (ImGui::BeginTable("##cpuprofTable", 3,
                              ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerH | ImGuiTableFlags_SizingFixedFit))
        {
            ImGui::TableSetupColumn("フェーズ", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableSetupColumn("ms", ImGuiTableColumnFlags_WidthFixed, 64.0f);
            ImGui::TableSetupColumn("占有", ImGuiTableColumnFlags_WidthFixed, 130.0f);
            ImGui::TableHeadersRow();

            for (size_t index : results_)
            {
                const Sample &r = samples_[index];
                ImGui::TableNextRow();

                // フェーズ名
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(r.label.c_str());

                // ms（右寄せ）
                ImGui::TableSetColumnIndex(1);
                char num[24];
                snprintf(num, sizeof(num), "%.3f", r.smoothedMs);
                float tw = ImGui::CalcTextSize(num).x;
                float avail = ImGui::GetContentRegionAvail().x;
                if (avail > tw)
                    ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - tw));
                ImGui::PushStyleColor(ImGuiCol_Text, DebugTheme::kTextReadOnly);
                ImGui::TextUnformatted(num);
                ImGui::PopStyleColor();

                // 占有バー（最大フェーズ基準）
                ImGui::TableSetColumnIndex(2);
                ImGui::PushStyleColor(ImGuiCol_PlotHistogram, DebugTheme::kAccentBlue);
                ImGui::ProgressBar(static_cast<float>(r.smoothedMs / maxMs), ImVec2(-1.0f, 12.0f), "");
                ImGui::PopStyleColor();
            }
            ImGui::EndTable();
        }
        ImGui::PushStyleColor(ImGuiCol_Text, DebugTheme::kTextDim);
        ImGui::TextWrapped("※「待ち(VSync/GPU)」が大きくCPUフェーズ計が予算内なら描画(GPU)/VSync待ち。"
                           "CPUフェーズ計だけで予算超過ならCPUバウンド。");
        ImGui::PopStyleColor();
    }
#endif
}

std::string CpuProfiler::FormatSummary() const
{
    std::string text = std::format("wall {:.2f} ms / total {:.2f} ms\n", smoothedWallMs_, smoothedTotalMs_);
    for (size_t index : results_)
    {
        text += std::format("  {} {:.3f}\n", samples_[index].label, samples_[index].smoothedMs);
    }
    return text;
}

} // namespace Hagine
