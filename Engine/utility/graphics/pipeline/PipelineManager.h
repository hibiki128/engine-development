#pragma once
#include "d3d12.h"
#include "ShaderRootSignature.h"
#include "string/stringUtility.h"
#include "wrl.h"
#include <Asset/AssetPath.h>
#include <DirectXCommon.h>
#include <array>
#include <cstdint>
#include <memory>
#include <nlohmann/json.hpp>
#include <string>
#include <unordered_map>
#include <vector>

namespace Hagine {
enum class BlendMode {
    // ブレンドなし
    None,
    // 通常ブレンド
    Normal,
    // 加算
    Add,
    // 減算
    Subtract,
    // 乗算
    Multiply,
    // スクリーン
    Screen,
};

inline void to_json(nlohmann::json &j, const BlendMode &mode)
{
    j = static_cast<int>(mode);
}

inline void from_json(const nlohmann::json &j, BlendMode &mode)
{
    mode = static_cast<BlendMode>(j.get<int>());
}

// ポストエフェクトのチェーン内のレンダーターゲットのフォーマット（リニアFP16）
inline constexpr DXGI_FORMAT kPostEffectChainFormat = DXGI_FORMAT_R16G16B16A16_FLOAT;

// バックバッファのフォーマット（最終合成先、シーンの描画先は DirectXCommon.h の kSceneColorFormat）
inline constexpr DXGI_FORMAT kBackBufferFormat = DXGI_FORMAT_R8G8B8A8_UNORM_SRGB;

enum class ShaderMode {
    None,
    Gray,
    Vignette,
    Smooth,
    Gauss,
    Outline,
    Depth,
    Blur,
    Cinematic,
    Dissolve,
    Random,
    FocusLine,
    Pixelate,
    Bloom,
    Retro,
    Shockwave,
    Monochrome,    // 完全な白黒（明度で白or黒に二値化）
    DepthOfField,  // 被写界深度（コンピュートシェーダー専用）
    Fxaa,          // アンチエイリアス（輪郭のギザギザを馴染ませる）
    ColorGrading,  // カラーグレーディング（画面全体の色味を作り込む）
    ChromaticAberration, // 色収差（画面端で赤青がずれる）
    FilmGrain,     // フィルムグレイン（細かいざらつき）
    LensDistortion, // レンズ歪み（広角レンズのような曲がり）
    HeightFog,     // 距離＋高さフォグ（コンピュートシェーダー専用）
    LightShaft,    // 光の筋（レイマーチ式・コンピュートシェーダー専用）
    Ssr,           // 画面内反射（コンピュートシェーダー専用・ディファード必須）
    RtReflection,  // RT反射（コンピュートシェーダー専用・ディファード＋レイトレーシング必須）
    Impact,        // 打撃インパクト（衝撃波の歪み・集中ブラー・色収差・フラッシュ・白黒の1コマ）
    // 以下は OffScreen/Fx/ のコンピュートシェーダー専用（PS版は素通し、追加は Count の手前）
    Sepia,            // セピア
    Posterize,        // ポスタリゼーション
    GradientMap,      // グラデーションマップ
    Invert,           // 反転・ソラリゼーション
    HueSaturation,    // 色相・彩度
    ColorIsolation,   // 一色だけ残す
    Thermal,          // サーモグラフィ
    NightVision,      // 暗視ゴーグル
    Sharpen,          // シャープ
    ColorOverlay,     // カラーオーバーレイ
    Kuwahara,         // 油絵風
    Watercolor,       // 水彩画風
    Toon,             // セル画風
    Sketch,           // 鉛筆画風
    Halftone,         // 網点
    Ascii,            // 文字アート
    Dither,           // ディザ・レトロゲーム機
    Emboss,           // レリーフ
    ShapeMosaic,      // 形モザイク
    Swirl,            // 渦巻き
    Bulge,            // 膨らみ・へこみ
    Wave,             // 画面の揺らぎ
    Kaleidoscope,     // 万華鏡
    Mirror,           // ミラー
    HeatHaze,         // 陽炎
    Underwater,       // 水中
    RainLens,         // 窓の水滴
    FrostedGlass,     // すりガラス
    Dizzy,            // めまい
    TiltShift,        // ミニチュア風
    MotionBlur,       // カメラのモーションブラー
    DirectionalBlur,  // 方向ブラー
    LensFlare,        // レンズフレア
    AnamorphicStreak, // 横に伸びる光の筋
    ScreenGodRays,    // 光芒（画面空間）
    NeonEdge,         // ネオン輪郭
    Crt,              // ブラウン管
    Glitch,           // グリッチ
    Vhs,              // ビデオテープ
    OldFilm,          // 古いフィルム
    Afterimage,       // 残像
    Letterbox,        // 黒帯
    Spotlight,        // スポットライト
    DangerVignette,   // ピンチ演出
    WorldScan,        // ワールドスキャン
    Count,
};

// ブレンドモードの数（BlendMode::Screen までの数）
inline constexpr int kBlendModeCount = static_cast<int>(BlendMode::Screen) + 1;

static_assert(static_cast<int>(ShaderMode::Count) <= 256, "パイプラインのキーはシェーダーモードを8bitで保持");

/// <summary>
/// 実行時に作ったピクセルシェーダーで3Dオブジェクトを描くパイプライン一式（マテリアルグラフ用）
/// </summary>
struct CustomObjectPipeline
{
    Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature;                         // ルートシグネチャ
    ShaderRootSignature reflected;                                                     // レジスタからルートパラメータ番号を引く情報
    std::array<Microsoft::WRL::ComPtr<ID3D12PipelineState>, kBlendModeCount> pipelines; // ブレンドモードごとのPSO
};

enum class PipelineType {
    Standard,
    Particle,
    Sprite,
    Render,
    Skinning,
    Line3d,
    Skybox,
    GPUParticle,
    ShadowMap,
    // ディファードの G-Buffer 書き込み（ルートシグネチャは Standard / Skinning と共通）
    GBuffer,
    GBufferSkinning,
    // ディファードの全画面ライティング
    DeferredLighting,
    // インスタンシング版（ルートシグネチャは非インスタンシング版と共通）
    StandardInstanced,
    GBufferInstanced,
    ShadowMapInstanced,
    // ポストエフェクトの最終結果をバックバッファ（sRGB）へ転写
    PresentCopy,
    // ポストエフェクトのチェーン出口（露出とトーンマップ）
    ToneMap,
    // 吹き出し（頂点ごとの色を持つ2Dの四角形）
    Bubble,
};

class PipelineManager {
  private:
    PipelineManager() = default;
    ~PipelineManager() = default;
    PipelineManager(PipelineManager &) = delete;
    PipelineManager &operator=(PipelineManager &) = delete;

  public:
    /// <summary>
    /// インスタンスの取得
    /// </summary>
    static PipelineManager *GetInstance() {
        static PipelineManager instance;
        return &instance;
    }

    /// <summary>
    /// 全パイプラインとルートシグネチャの破棄
    /// </summary>
    void Finalize();

    /// <summary>
    /// 初期化
    /// </summary>
    void Initialize(DirectXCommon *pDxCommon);

    /// <summary>
    /// 全パイプラインとルートシグネチャの再生成（GPU の完了待ちの後に呼び出し）
    /// </summary>
    void Reload();

    /// <summary>
    /// パイプラインの取得
    /// </summary>
    Microsoft::WRL::ComPtr<ID3D12PipelineState> GetPipeline(PipelineType type, BlendMode blendMode = BlendMode::Normal, ShaderMode shaderMode = ShaderMode::None);

    /// <summary>
    /// ルートシグネチャの取得
    /// </summary>
    Microsoft::WRL::ComPtr<ID3D12RootSignature> GetRootSignature(PipelineType type, ShaderMode shaderMode = ShaderMode::None);

    /// <summary>
    /// パイプライン・ルートシグネチャ・トポロジーの設定
    /// </summary>
    void DrawCommonSetting(PipelineType type, BlendMode blendMode = BlendMode::Normal, ShaderMode shaderMode = ShaderMode::None);

    /// <summary>
    /// リフレクションから生成したルートシグネチャの情報を取得
    /// </summary>
    /// <param name="type">パイプライン種別</param>
    /// <param name="shaderMode">シェーダーモード</param>
    /// <returns>const ShaderRootSignature*: リフレクションから生成していない種別では nullptr</returns>
    const ShaderRootSignature *GetReflectedRootSignature(PipelineType type,
                                                         ShaderMode shaderMode = ShaderMode::None) const;

    /// <summary>
    /// 直近の DrawCommonSetting でバインドしたルートシグネチャの情報を取得
    /// </summary>
    /// <returns>const ShaderRootSignature*: リフレクションから生成していないパイプラインでは nullptr</returns>
    const ShaderRootSignature *GetCurrentRootSignature() const { return pCurrentRootSignature_; }

    /// <summary>
    /// 実行時に作ったピクセルシェーダーで3Dオブジェクト用のパイプラインを生成（頂点シェーダーは通常描画と共通）
    /// </summary>
    /// <param name="pixelShaderSource">ピクセルシェーダーの HLSL</param>
    /// <param name="virtualPath">ソースの置き場所とみなすパス（#include の基準）</param>
    /// <param name="outError">失敗したときの理由</param>
    /// <returns>作ったもの（失敗したら nullptr）</returns>
    std::unique_ptr<CustomObjectPipeline> CreateCustomObjectPipeline(const std::string &pixelShaderSource,
                                                                     const std::wstring &virtualPath,
                                                                     std::string &outError);

    /// <summary>
    /// CreateCustomObjectPipeline で生成したパイプラインの設定（DrawCommonSetting の代わり）
    /// </summary>
    /// <param name="pipeline">積むパイプライン</param>
    /// <param name="blendMode">ブレンドモード</param>
    void SetCustomObjectPipeline(const CustomObjectPipeline &pipeline, BlendMode blendMode);

    /// <summary>
    /// シェーダーのフォルダ（shaders/ の1つ上まで）
    /// </summary>
    const std::wstring &GetShaderRoot() const { return shaderPath; }

  private:
    /// <summary>
    /// 3Dオブジェクト用の PSO を生成（通常描画とマテリアルグラフで共通）
    /// </summary>
    Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateObjectPipelineState(ID3D12RootSignature *pRootSignature, BlendMode blendMode,
                                                                          IDxcBlob *pVertexShader, IDxcBlob *pPixelShader);

    /// <summary>
    /// リフレクション用にコンパイルするシェーダー1本分の指定
    /// </summary>
    struct ShaderStageFile
    {
        std::wstring path;                                            // shaders ルートからの相対パスを含む完全パス
        const wchar_t *profile = L"vs_6_0";                           // コンパイルプロファイル
        D3D12_SHADER_VISIBILITY visibility = D3D12_SHADER_VISIBILITY_ALL; // このステージの可視性
    };

    /// <summary>
    /// 複数のシェーダーのリフレクションからルートシグネチャを生成して登録
    /// </summary>
    /// <param name="type">登録先のパイプライン種別</param>
    /// <param name="shaderMode">登録先のシェーダーモード</param>
    /// <param name="shaders">対象シェーダー（ルートシグネチャを共有する派生シェーダーも含める）</param>
    /// <param name="options">生成時の指定</param>
    /// <returns>生成したルートシグネチャ（失敗時は nullptr）</returns>
    Microsoft::WRL::ComPtr<ID3D12RootSignature> BuildReflectedRootSignature(
        PipelineType type, ShaderMode shaderMode,
        const std::vector<ShaderStageFile> &shaders,
        const ShaderRootSignature::BuildOptions &options);

    /// <summary>
    /// 生成済みのリフレクション情報を別のパイプライン種別へも登録（G-Buffer版・インスタンシング版など）
    /// </summary>
    /// <param name="from">コピー元の種別</param>
    /// <param name="to">コピー先の種別</param>
    void AliasReflectedRootSignature(PipelineType from, PipelineType to);

    /// <summary>
    /// 頂点シェーダーをコンパイルし、入力レイアウトをリフレクションから構築
    /// </summary>
    /// <param name="path">頂点シェーダーの完全パス</param>
    /// <param name="outLayout">入力レイアウトの受け取り先（PSO 生成まで保持）</param>
    /// <returns>IDxcBlob*: コンパイル済みバイナリ（呼び出し側で Release）</returns>
    IDxcBlob *CompileVertexShaderWithLayout(const std::wstring &path, ShaderInputLayout &outLayout);

    // 全パイプラインの生成
    void CreateAllPipelines();

    // 標準パイプライン関連
    void CreateStandardPipelines();
    Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateRootSignature();
    Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateGraphicsPipeline(Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature, BlendMode blendMode, bool instanced = false);

    // パーティクル関連
    void CreateParticlePipelines();
    Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateParticleRootSignature();
    Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateParticleGraphicsPipeline(Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature, BlendMode blendMode);

    // GPUパーティクル関連
    void CreateGPUParticlePipelines();
    Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateGPUParticleRootSignature();
    Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateGPUParticleGraphicsPipeline(Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature, BlendMode blendMode);

    // スプライト関連
    void CreateSpritePipelines();
    Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateSpriteRootSignature();
    Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateSpriteGraphicsPipeline(Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature, BlendMode blendMode);

    // 吹き出し関連
    void CreateBubblePipelines();
    Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateBubbleGraphicsPipeline(Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature);

    // レンダー関連
    void CreateRenderPipelines();
    Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateRenderRootSignature(ShaderMode shaderMode);
    Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateRenderGraphicsPipeline(Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature, ShaderMode shaderMode);

    // スキニング関連
    void CreateSkinningPipelines();
    Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateSkinningRootSignature();
    Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateSkinningGraphicsPipeline(Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature);

    // 3Dライン関連
    void CreateLine3dPipelines();
    Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateLine3dRootSignature();
    Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateLine3dGraphicsPipeline(Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature);

    // ディファード関連
    void CreateDeferredPipelines();
    /// <summary>
    /// G-Buffer 書き込みの PSO を生成（ルートシグネチャは Standard / Skinning を流用）
    /// </summary>
    /// <param name="rootSignature">流用するルートシグネチャ</param>
    /// <param name="skinned">スキニング版の頂点シェーダーを使うか</param>
    /// <param name="instanced">インスタンシング版の頂点シェーダーを使うか</param>
    Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateGBufferGraphicsPipeline(Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature, bool skinned, bool instanced = false);
    Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateDeferredLightingRootSignature();
    Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateDeferredLightingGraphicsPipeline(Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature);

    // スカイボックス関連
    void CreateSkyboxPipelines();
    Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateSkyboxRootSignature();
    Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateSkyboxGraphicsPipeline(Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature);

    // シャドウマップ関連
    void CreateShadowMapPipelines();
    Microsoft::WRL::ComPtr<ID3D12RootSignature> CreateShadowMapRootSignature();
    Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateShadowMapGraphicsPipeline(Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature, bool instanced = false);

    /// <summary>
    /// シェーダーモードに対応するポストエフェクトのピクセルシェーダーのパスを取得
    /// </summary>
    /// <param name="shaderMode">シェーダーモード</param>
    /// <returns>std::wstring: ピクセルシェーダーの完全パス</returns>
    std::wstring GetPostEffectPixelShaderPath(ShaderMode shaderMode) const;

    /// <summary>
    /// DrawCommonSetting で設定する組
    /// </summary>
    struct DrawState
    {
        ID3D12PipelineState *pPipeline = nullptr;            // パイプライン
        ID3D12RootSignature *pRootSignature = nullptr;       // ルートシグネチャ
        const ShaderRootSignature *pReflected = nullptr;     // リフレクション情報（未生成の種別は nullptr）
    };

  private:
    DirectXCommon *pDxCommon_; // DirectX の共通処理

    std::wstring shaderPath = Hagine::StringUtility::ConvertString(AssetPath::EngineRoot()); // エンジンのシェーダーのルート

    std::unordered_map<uint32_t, Microsoft::WRL::ComPtr<ID3D12PipelineState>> pipelines_;    // パイプライン
    std::unordered_map<uint32_t, Microsoft::WRL::ComPtr<ID3D12RootSignature>> rootSignatures_; // ルートシグネチャ
    std::unordered_map<uint32_t, ShaderRootSignature> reflectedRootSignatures_;               // リフレクションから生成したルートシグネチャの情報
    std::unordered_map<uint32_t, DrawState> drawStates_;                                      // DrawCommonSetting 用に引き当て済みの組
    const ShaderRootSignature *pCurrentRootSignature_ = nullptr;                              // 直近に DrawCommonSetting でバインドしたもの

    /// <summary>
    /// パイプラインのキーを生成
    /// </summary>
    uint32_t MakePipelineKey(PipelineType type, BlendMode blendMode, ShaderMode shaderMode) const;

    /// <summary>
    /// ルートシグネチャのキーを生成
    /// </summary>
    uint32_t MakeRootSignatureKey(PipelineType type, ShaderMode shaderMode) const;

    /// <summary>
    /// 全画面ポストエフェクト用のパイプラインを生成
    /// </summary>
    /// <param name="psPath">ピクセルシェーダーのパス</param>
    /// <param name="rootSignature">ルートシグネチャ</param>
    /// <param name="rtvFormat">書き込み先のフォーマット（最終合成のみ sRGB）</param>
    Microsoft::WRL::ComPtr<ID3D12PipelineState> CreateFullScreenPostEffectPipeline(const std::wstring &psPath, Microsoft::WRL::ComPtr<ID3D12RootSignature> rootSignature, DXGI_FORMAT rtvFormat = kPostEffectChainFormat);

};
} // namespace Hagine
