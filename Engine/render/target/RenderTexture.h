#pragma once
#include "OffScreen.h"
#include <2d/Sprite.h>
#include <camera/projection/ViewProjection.h>
#include <d3d12.h>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <wrl.h>

namespace Hagine {

/// <summary>
/// 描画テクスチャに置くスプライト1枚
/// </summary>
struct RenderTextureSprite
{
    std::string name;                         // 名前
    std::string texturePath;                  // 画像（images ルートからの相対）
    Vector2 position = {0.0f, 0.0f};          // 位置（描画テクスチャのピクセル座標）
    Vector2 size = {100.0f, 100.0f};          // 大きさ
    float rotation = 0.0f;                    // 回転（ラジアン）
    Vector2 anchor = {0.5f, 0.5f};            // 基準点
    Vector4 color = {1.0f, 1.0f, 1.0f, 1.0f}; // 色
    BlendMode blendMode = BlendMode::Normal;  // 合成
    bool visible = true;                      // 表示
    std::unique_ptr<Sprite> sprite;           // 描画本体
};

/// <summary>
/// 描画テクスチャの設定（保存する値）
/// </summary>
struct RenderTextureSettings
{
    uint32_t width = 512;                          // 幅
    uint32_t height = 512;                         // 高さ
    Vector4 clearColor = {0.0f, 0.0f, 0.0f, 1.0f}; // 背景色
    bool active = true;                            // 毎フレーム描き直すか
    std::string cameraName;                        // 3D を映すカメラ（空なら映さない）
    bool followScreen = false;                     // メイン画面と同じ視点・大きさで映すか（カメラより優先）
    std::string fitObject;                         // メイン画面の視点で、この板の UV 0〜1 を全体に映す（空なら画面全体）
    bool drawSky = true;                           // 空を描くか
    bool drawObjects = true;                       // オブジェクトを描くか
    bool drawParticles = true;                     // パーティクルを描くか
    bool hideUsers = true;                         // この描画テクスチャを貼った物を映さないか
    bool toneMap = false;                          // トーンマップを掛けるか
};

/// <summary>
/// 画面とは別の描画先（スプライト・カメラの映像・コードからの描画にポストエフェクトを掛け、テクスチャとして使う）
/// </summary>
class RenderTexture
{
  public:
    static constexpr uint32_t kMinSize = 8;    // 大きさの下限
    static constexpr uint32_t kMaxSize = 4096; // 大きさの上限

    /// <summary>
    /// コンストラクタ
    /// </summary>
    /// <param name="name">名前（テクスチャ名は "RenderTexture/名前"）</param>
    /// <param name="width">幅</param>
    /// <param name="height">高さ</param>
    RenderTexture(const std::string &name, uint32_t width, uint32_t height);

    /// <summary>
    /// コンストラクタ（テクスチャ名を登録しない内部用）
    /// </summary>
    /// <param name="width">幅</param>
    /// <param name="height">高さ</param>
    /// <param name="clearColor">背景色</param>
    RenderTexture(uint32_t width, uint32_t height, const Vector4 &clearColor);

    /// <summary>
    /// デストラクタ（GPU のリソースは数フレーム預けてから解放）
    /// </summary>
    ~RenderTexture();

    RenderTexture(const RenderTexture &) = delete;
    RenderTexture &operator=(const RenderTexture &) = delete;

    /// <summary>
    /// 中身を描いてポストエフェクトを掛ける
    /// </summary>
    /// <param name="mainViewProjection">メインのカメラ（カメラ未指定のときコードからの描画へ渡す）</param>
    /// <param name="viewIndex">使ってよい RenderView の番号（0 なら 3D とコードからの描画は行わない）</param>
    void Render(const ViewProjection &mainViewProjection, int viewIndex);

    /// <summary>
    /// 3D を描くために RenderView の番号が要るか
    /// </summary>
    bool NeedsView() const;

    /// ===================================================
    /// コードからの描画
    /// ===================================================

    /// <summary>
    /// 描画処理を登録（同じ名前なら差し替え）
    /// </summary>
    /// <param name="name">登録名</param>
    /// <param name="draw">描画処理（カメラ指定時はそのカメラ、無ければメインのカメラが渡る）</param>
    void Register(const std::string &name, std::function<void(const ViewProjection &)> draw);

    /// <summary>
    /// 描画処理の登録を解除
    /// </summary>
    /// <param name="name">登録名</param>
    void Unregister(const std::string &name);

    /// ===================================================
    /// スプライト
    /// ===================================================

    /// <summary>
    /// スプライトを追加（名前が重なれば連番を付ける）
    /// </summary>
    /// <param name="name">名前</param>
    /// <param name="texturePath">画像</param>
    /// <returns>RenderTextureSprite*: 追加したもの</returns>
    RenderTextureSprite *AddSprite(const std::string &name, const std::string &texturePath);

    /// <summary>
    /// スプライトを外す
    /// </summary>
    /// <param name="name">名前</param>
    void RemoveSprite(const std::string &name);

    /// <summary>
    /// 名前でスプライトを探す
    /// </summary>
    /// <param name="name">名前</param>
    /// <returns>RenderTextureSprite*: 無ければ nullptr</returns>
    RenderTextureSprite *FindSprite(const std::string &name);

    /// <summary>
    /// スプライトの描画順を入れ替える
    /// </summary>
    /// <param name="from">動かす番号</param>
    /// <param name="to">移動先の番号</param>
    void MoveSprite(int from, int to);

    /// <summary>
    /// スプライトの画像を差し替える
    /// </summary>
    /// <param name="sprite">対象</param>
    /// <param name="texturePath">画像</param>
    void SetSpriteTexture(RenderTextureSprite &sprite, const std::string &texturePath);

    /// <summary>
    /// スプライト一覧（描画順）
    /// </summary>
    std::vector<std::unique_ptr<RenderTextureSprite>> &GetSprites() { return sprites_; }

    /// ===================================================
    /// 設定
    /// ===================================================

    /// <summary>
    /// 大きさを変える（描画先を作り直し、エフェクトは引き継ぐ）
    /// </summary>
    /// <param name="width">幅</param>
    /// <param name="height">高さ</param>
    void Resize(uint32_t width, uint32_t height);

    /// <summary>
    /// 背景色を変える（描画先のクリア値も合わせて作り直す）
    /// </summary>
    /// <param name="color">背景色</param>
    void SetClearColor(const Vector4 &color);

    /// <summary>
    /// 3D を映すカメラを設定（空で映さない）
    /// </summary>
    /// <param name="cameraName">カメラ名</param>
    void SetCamera(const std::string &cameraName) { settings_.cameraName = cameraName; }

    /// <summary>
    /// メイン画面と同じ視点・大きさで映すかを設定（画面の UV で貼る用）
    /// </summary>
    /// <param name="follow">合わせるなら true</param>
    void SetFollowScreen(bool follow) { settings_.followScreen = follow; }

    /// <summary>
    /// メイン画面の視点で、板の UV 0〜1 を全体に映すようにする（空で画面全体）
    /// </summary>
    /// <param name="objectName">板にするオブジェクトの名前</param>
    void SetFitObject(const std::string &objectName) { settings_.fitObject = objectName; }

    /// <summary>
    /// 毎フレーム描き直すか（止めると最後の絵のまま）
    /// </summary>
    void SetActive(bool active) { settings_.active = active; }

    /// <summary>
    /// 設定（大きさ・背景色は Resize / SetClearColor で変える）
    /// </summary>
    RenderTextureSettings &GetSettings() { return settings_; }
    const RenderTextureSettings &GetSettings() const { return settings_; }

    /// <summary>
    /// ポストエフェクト（AddEffect / GetEffectParams で操作）
    /// </summary>
    OffScreen *GetOffScreen() { return offScreen_.get(); }

    /// <summary>
    /// 名前
    /// </summary>
    const std::string &GetName() const { return name_; }

    /// <summary>
    /// オブジェクトやスプライトに渡すテクスチャ名（"RenderTexture/名前"）
    /// </summary>
    std::string GetTexturePath() const;

    /// <summary>
    /// 描いた結果の GPU ハンドル（ImGui 表示用）
    /// </summary>
    D3D12_GPU_DESCRIPTOR_HANDLE GetResultHandle() const;

    /// <summary>
    /// 描いた結果の SRV 番号
    /// </summary>
    uint32_t GetResultSrvIndex() const;

    /// <summary>
    /// 一度でも描いたか
    /// </summary>
    bool HasRendered() const { return hasRendered_; }

    /// <summary>
    /// 設定・スプライト・エフェクトを JSON にする
    /// </summary>
    json ToJson() const;

    /// <summary>
    /// JSON から設定・スプライト・エフェクトを戻す
    /// </summary>
    /// <param name="source">ToJson で作った JSON</param>
    void FromJson(const json &source);

  private:
    friend class RenderTextureManager;

    /// <summary>
    /// 名前を変える（テクスチャ名の差し先も移す。RenderTextureManager から呼ぶ）
    /// </summary>
    /// <param name="name">新しい名前</param>
    void Rename(const std::string &name);

    /// <summary>
    /// 描画先・深度・ポストエフェクトを作る
    /// </summary>
    void CreateTargets();

    /// <summary>
    /// 描画先・深度・ポストエフェクトを預けて手放す（エフェクトの設定は JSON で返す）
    /// </summary>
    json ReleaseTargets();

    /// <summary>
    /// スプライトの値を描画本体へ写す
    /// </summary>
    /// <param name="sprite">対象</param>
    void ApplySprite(RenderTextureSprite &sprite);

    /// <summary>
    /// カメラの映像を描くときのビュー射影を作る
    /// </summary>
    /// <param name="source">元のカメラ</param>
    void BuildCameraViewProjection(const ViewProjection &source);

    /// <summary>
    /// 目の位置から板を窓にして見るビュー射影を作る（板の UV 0〜1 が描画テクスチャ全体になる）
    /// </summary>
    /// <param name="eye">目になるカメラ</param>
    /// <param name="boardName">板にするオブジェクトの名前</param>
    /// <returns>作れたか（板が無い・裏から見ている・つぶれているときは false）</returns>
    bool BuildBoardViewProjection(const ViewProjection &eye, const std::string &boardName);

    /// <summary>
    /// リソースの状態を変える
    /// </summary>
    static void Transition(ID3D12GraphicsCommandList *pCommandList, ID3D12Resource *pResource,
                           D3D12_RESOURCE_STATES &state, D3D12_RESOURCE_STATES next);

    std::string name_;              // 名前
    RenderTextureSettings settings_; // 設定
    bool bindTexture_ = true;       // テクスチャ名で引けるようにするか

    std::vector<std::unique_ptr<RenderTextureSprite>> sprites_;                            // スプライト（描画順）
    std::vector<std::pair<std::string, std::function<void(const ViewProjection &)>>> draws_; // コードからの描画

    // ---- GPU ----
    bool created_ = false;
    bool hasRendered_ = false;
    Microsoft::WRL::ComPtr<ID3D12Resource> color_;   // シーンを描く先（HDR）
    Microsoft::WRL::ComPtr<ID3D12Resource> depth_;   // 深度
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> dsvHeap_;
    D3D12_CPU_DESCRIPTOR_HANDLE rtv_{};
    D3D12_CPU_DESCRIPTOR_HANDLE dsv_{};
    D3D12_RESOURCE_STATES colorState_ = D3D12_RESOURCE_STATE_GENERIC_READ;
    D3D12_RESOURCE_STATES depthState_ = D3D12_RESOURCE_STATE_DEPTH_WRITE;
    uint32_t colorSrvIndex_ = 0;            // シーンの SRV（ポストエフェクトの入力）
    std::unique_ptr<OffScreen> offScreen_;  // ポストエフェクト
    json pendingEffects_;                    // 描画先を作る前に受け取ったエフェクトの設定

    ViewProjection cameraViewProjection_; // カメラの映像を描くときの行列（定数バッファは持たない）
};

} // namespace Hagine
