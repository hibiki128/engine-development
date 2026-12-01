#pragma once
#include "MaterialGraph.h"
#include <d3d12.h>
#include <graphics/pipeline/PipelineManager.h>
#include <resource/FrameUploadBuffer.h>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <wrl.h>

namespace Hagine {

/// <summary>
/// マテリアルグラフの定数バッファ（b7）
/// </summary>
struct MaterialGraphParamsGPU
{
    Vector4 settings;                             // x = ライトを当てるか, y = アルファを捨てるしきい値
    Vector4 time;                                 // x = 経過秒
    Vector4 values[MaterialGraph::kMaxValues];    // グラフの値
};

/// <summary>
/// マテリアルグラフの読み込み・コンパイル・時間をまとめる
/// </summary>
class MaterialGraphManager
{
  public:
    /// <summary>
    /// 読み込んだグラフ1つ
    /// </summary>
    struct Entry
    {
        std::string name;                               // 名前（ファイル名）
        MaterialGraph graph;                            // グラフ
        MaterialGraphLayout layout;                     // 値とテクスチャの置き場所（コンパイルが通ったもの）
        std::unique_ptr<CustomObjectPipeline> pipeline; // パイプライン（コンパイルが通ったもの）
        std::string source;                             // 最後に作った HLSL
        std::string error;                              // 最後のコンパイルの失敗理由（通れば空）
        bool modified = false;                          // 保存していない変更があるか
    };

    /// <summary>
    /// インスタンスを取得
    /// </summary>
    static MaterialGraphManager *GetInstance();

    /// <summary>
    /// 名前でグラフを取る（読み込んでいなければファイルから読んでコンパイル）
    /// </summary>
    /// <param name="name">名前</param>
    /// <returns>Entry*: ファイルが無ければ nullptr</returns>
    Entry *Get(const std::string &name);

    /// <summary>
    /// 新しいグラフを作る（保存するまでファイルは作らない）
    /// </summary>
    /// <param name="name">名前</param>
    /// <returns>Entry*: 同じ名前があれば nullptr</returns>
    Entry *CreateNew(const std::string &name);

    /// <summary>
    /// HLSL を作り直してコンパイルする（つながりやノードを変えたとき）
    /// </summary>
    /// <param name="entry">対象</param>
    void Compile(Entry &entry);

    /// <summary>
    /// ファイルへ保存
    /// </summary>
    /// <param name="name">名前</param>
    /// <returns>bool: 書けたら true</returns>
    bool Save(const std::string &name);

    /// <summary>
    /// 保存済みのグラフの名前一覧
    /// </summary>
    std::vector<std::string> ListFiles() const;

    /// <summary>
    /// フレームの頭で呼ぶ（時間を進め、預かり物を手放す）
    /// </summary>
    void BeginFrame();

    /// <summary>
    /// 経過時間（秒）
    /// </summary>
    float GetTime() const { return time_; }

    /// <summary>
    /// GPU が使い終わるまで預かる
    /// </summary>
    template <typename T>
    void Retire(std::unique_ptr<T> object)
    {
        if (object)
        {
            retired_.push_back({std::shared_ptr<void>(std::move(object)), kRetireFrames});
        }
    }

    /// <summary>
    /// GPU が使い終わるまで預かる
    /// </summary>
    template <typename T>
    void Retire(Microsoft::WRL::ComPtr<T> object)
    {
        if (object)
        {
            T *pRaw = object.Detach();
            retired_.push_back({std::shared_ptr<void>(pRaw, [](void *p) { static_cast<T *>(p)->Release(); }), kRetireFrames});
        }
    }

    /// <summary>
    /// 終了処理
    /// </summary>
    void Finalize();

    /// <summary>
    /// グラフのファイルの実パス（jsons/MaterialGraph/名前.json）
    /// </summary>
    static std::string FilePath(const std::string &name);

  private:
    MaterialGraphManager() = default;
    ~MaterialGraphManager() = default;
    MaterialGraphManager(const MaterialGraphManager &) = delete;
    MaterialGraphManager &operator=(const MaterialGraphManager &) = delete;

    /// <summary>
    /// 預かり物
    /// </summary>
    struct RetiredEntry
    {
        std::shared_ptr<void> object; // 手放すまで持っておく物
        int framesLeft = 0;           // 残りフレーム
    };

    static constexpr int kRetireFrames = 4; // 預かるフレーム数

    std::vector<RetiredEntry> retired_;                     // 預かり物
    std::map<std::string, std::unique_ptr<Entry>> entries_; // 読み込んだグラフ
    float time_ = 0.0f;                                     // 経過時間
};

/// <summary>
/// オブジェクト1つぶんのマテリアルグラフ（パラメータの値を個別に持つ）
/// </summary>
class MaterialGraphInstance
{
  public:
    /// <summary>
    /// コンストラクタ
    /// </summary>
    /// <param name="graphName">使うグラフの名前</param>
    explicit MaterialGraphInstance(const std::string &graphName);

    /// <summary>
    /// デストラクタ（定数バッファは数フレーム預けてから解放）
    /// </summary>
    ~MaterialGraphInstance();

    MaterialGraphInstance(const MaterialGraphInstance &) = delete;
    MaterialGraphInstance &operator=(const MaterialGraphInstance &) = delete;

    /// <summary>
    /// 使うグラフの名前
    /// </summary>
    const std::string &GetGraphName() const { return graphName_; }

    /// <summary>
    /// 描ける状態か（コンパイルが一度でも通っているか）
    /// </summary>
    bool IsReady() const;

    /// <summary>
    /// パイプラインを積む
    /// </summary>
    /// <param name="blendMode">ブレンドモード</param>
    void BindPipeline(BlendMode blendMode) const;

    /// <summary>
    /// 定数バッファとテクスチャを差す（パイプラインを積んだ後・モデルを描く前）
    /// </summary>
    void BindResources();

    /// <summary>
    /// パラメータの値を変える（このオブジェクトだけ）
    /// </summary>
    /// <param name="name">パラメータ名</param>
    /// <param name="value">値（数値パラメータは x を使う）</param>
    void SetParam(const std::string &name, const Vector4 &value) { overrides_[name] = value; }

    /// <summary>
    /// パラメータの値を変える（このオブジェクトだけ）
    /// </summary>
    /// <param name="name">パラメータ名</param>
    /// <param name="value">値</param>
    void SetParam(const std::string &name, float value) { overrides_[name] = {value, value, value, value}; }

    /// <summary>
    /// パラメータをグラフの値へ戻す
    /// </summary>
    /// <param name="name">パラメータ名</param>
    void ResetParam(const std::string &name) { overrides_.erase(name); }

    /// <summary>
    /// 変えたパラメータを全部グラフの値へ戻す
    /// </summary>
    void ClearParams() { overrides_.clear(); }

    /// <summary>
    /// このオブジェクトで変えたパラメータ
    /// </summary>
    const std::map<std::string, Vector4> &GetOverrides() const { return overrides_; }

  private:
    std::string graphName_;                     // 使うグラフの名前
    MaterialGraphManager::Entry *pEntry_ = nullptr; // グラフ（名前から引いたもの）
    FrameUploadBuffer constantBuffer_;
    MaterialGraphParamsGPU *pData_ = nullptr;
    std::map<std::string, Vector4> overrides_;  // このオブジェクトだけの値
};

} // namespace Hagine
