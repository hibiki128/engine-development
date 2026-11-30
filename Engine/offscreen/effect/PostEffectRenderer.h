#pragma once
#include "PostEffectChain.h"
#include "RendererBuffer.h"

/// @brief ポストエフェクトの描画を担当するクラス
/// PostEffectChainのスロット順にエフェクトをピンポンバッファで適用し
/// 最終結果をfinalResultTextureに書き込む
namespace Hagine {

/// <summary>
/// ポストエフェクトの入力（チェーンの先頭が読む画と深度）
/// </summary>
struct PostEffectSource
{
    ID3D12Resource *color = nullptr;        // 入力画像（GENERIC_READ 状態で渡す）
    D3D12_GPU_DESCRIPTOR_HANDLE colorSrv{}; // 入力画像のSRV
    ID3D12Resource *depth = nullptr;        // 深度（無ければメイン画面の深度で代用）
    uint32_t width = 0;                     // 幅
    uint32_t height = 0;                    // 高さ
};

class PostEffectRenderer
{
  public:
    void Initialize(DirectXCommon *pDxCommon, SrvManager *pSrvManager, PipelineManager *psoManager);

    /// <summary>
    /// メイン画面以外の描画先用に初期化
    /// </summary>
    /// <param name="pDxCommon">DirectX共通処理</param>
    /// <param name="pSrvManager">SRVマネージャー</param>
    /// <param name="psoManager">パイプライン管理</param>
    /// <param name="source">チェーンの入力</param>
    void InitializeForTarget(DirectXCommon *pDxCommon, SrvManager *pSrvManager, PipelineManager *psoManager,
                             const PostEffectSource &source);

    /// <summary>
    /// 確保したバッファを数フレーム後に返す（InitializeForTarget で作ったもの用）
    /// </summary>
    void Release();

    /// @brief エフェクトチェーンを適用して描画する
    void Draw(PostEffectChain &effectChain, float deltaTime);

    /// @brief エフェクト適用のみ（バックバッファへのコピーなし）
    void DrawWithoutCopy(PostEffectChain &effectChain, float deltaTime);

    /// @brief finalResultへのUI合成パス開始（GENERIC_READ→RENDER_TARGET）
    void BeginCompositePass();

    /// @brief UI合成パス終了（RENDER_TARGET→GENERIC_READ）
    void EndCompositePass();

    /// @brief 前ステージの最終結果をオフスクリーンテクスチャに描画（マルチステージ用）
    void BlitToOffScreen(D3D12_GPU_DESCRIPTOR_HANDLE srcSrv);

    uint32_t GetFinalResultSrvIndex() const { return renderBuffer_.GetFinalResultSrvIndex(); }

    /// @brief 最終結果（ポストエフェクト・UI・シーン遷移まで済んだ画）。合成の外では GENERIC_READ 状態
    ID3D12Resource *GetFinalResultResource() const { return renderBuffer_.GetFinalResultResource().Get(); }
    void CopyFinalResultToBackBuffer();

    /// <summary>
    /// このステージでトーンマップを掛けるかどうかを設定する。
    /// 画面に出る最後のステージだけ true にすること。
    /// 中間ステージの結果は次のステージの背景として重ねられるので、
    /// そこで掛けてしまうと背景にだけ二重に掛かって暗く沈む
    /// </summary>
    /// <param name="apply">掛けるなら true</param>
    void SetApplyToneMap(bool apply) { applyToneMap_ = apply; }

  private:
    /// @brief 今の入力（メイン画面なら毎回 DirectXCommon から引く）
    PostEffectSource Source() const;

    /// @brief 描画先の大きさのビューポートを張る（メイン画面以外のときだけ）
    void BeginTarget();

    /// @brief レンダリング用のビューポートへ戻す（メイン画面以外のときだけ）
    void EndTarget();

    /// @brief エフェクトなしで最終結果テクスチャに直接コピー
    void DrawToFinalResult();

    /// @brief 有効なエフェクトをピンポンバッファ上で順に適用し、最後に最終結果へ書き戻す
    void ApplyEffectChain(PostEffectChain &effectChain, const std::vector<int> &enabledIndices);

    /// @brief チェーンの出口。ピンポン(HDR) → 最終結果へトーンマップして写す
    /// @param srcPingPong 最後に書き込んだピンポンバッファのインデックス
    void ResolveChainToFinalResult(int srcPingPong);

    /// @brief 指定テクスチャを全画面へ写す。最後のステージならトーンマップを通す
    /// @param srcSrv 写し元のSRV
    void DrawToneMapped(D3D12_GPU_DESCRIPTOR_HANDLE srcSrv);

    /// @brief コンピュートシェーダー版エフェクトを実行する
    /// @return 実行できたら true。CS未対応・生成失敗なら false（呼び出し側がPS版へフォールバック）
    bool DispatchComputeEffect(const EffectSlot &slot,
                               bool isFirstInput,
                               int inputPingPong,
                               int outputPingPong);

    /// @brief CS用の連続したSRVデスクリプタ領域を確保する
    void InitializeComputeSrvTable();

    /// @brief CSの入力指定に従って、SRVテーブルへデスクリプタをコピーする
    /// @return テーブル先頭のGPUハンドル
    D3D12_GPU_DESCRIPTOR_HANDLE BuildComputeSrvTable(const std::vector<ComputeInput> &inputs,
                                                     bool isFirstInput,
                                                     int inputPingPong,
                                                     bool readFromScratch);

    /// @brief 1つのエフェクトを適用して描画する
    /// @param slot             適用するエフェクトスロット
    /// @param isFirstInput     trueならオフスクリーンバッファ、falseならピンポンバッファを入力とする
    /// @param inputPingPong    入力ピンポンバッファのインデックス
    /// @param outputRtvIndex   出力先(-2=最終結果, 0/1=ピンポンバッファ)
    void DrawSingleEffect(const EffectSlot &slot,
                          bool isFirstInput,
                          int inputPingPong,
                          int outputRtvIndex);

    DirectXCommon *pDxCommon_ = nullptr;
    SrvManager *pSrvManager_ = nullptr;
    PipelineManager *pPsoManager_ = nullptr;
    RenderBuffer renderBuffer_;
    D3D12_CPU_DESCRIPTOR_HANDLE dsvHandle_{};
    D3D12_CPU_DESCRIPTOR_HANDLE finalResultRtvHandle_{};

    // コンピュートシェーダー用のSRVテーブル。
    // デスクリプタテーブルはヒープ上で連続している必要があるため、専用の連続領域を確保しておく。
    //
    // 1つのテーブルを使い回すことはできない。ディスパッチはコマンドリストに積まれるだけで
    // 実行はあとなので、同じフレーム内で次のエフェクトがテーブルを書き換えると、
    // 先に積んだディスパッチまで書き換え後のデスクリプタを読んでしまう。
    // そのためテーブルをリング状に複数持ち、ディスパッチごとに次のテーブルへ進める。
    // 全ての描画先で共有するリング（最初の初期化で1度だけ確保）
    static constexpr uint32_t kComputeSrvTableSize = 4;    // 1テーブルあたりのSRV数（t0..t3）
    static constexpr uint32_t kComputeSrvTableCount = 384; // リングの長さ（描画先が複数あるぶんの余裕）
    static inline uint32_t computeSrvTableBaseIndex_ = 0;
    static inline uint32_t computeSrvTableCursor_ = 0;
    static inline bool computeSrvTableReady_ = false;

    // いまディスパッチしているエフェクト（ComputeInput::History の差し先を引くため）
    IPostEffectParams *pCurrentParams_ = nullptr;

    // 画面に出る最後のステージだけ true。DrawSystem が毎フレーム設定する
    bool applyToneMap_ = true;

    bool customTarget_ = false; // メイン画面以外の描画先か
    PostEffectSource source_{}; // メイン画面以外のときの入力
};
} // namespace Hagine
