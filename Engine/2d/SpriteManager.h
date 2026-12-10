#pragma once
#include "Sprite.h"
#include <graphics/pipeline/PipelineManager.h>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>
#ifdef USE_IMGUI
#include <nlohmann/json.hpp>
#endif // USE_IMGUI

namespace Hagine {
/// <summary>
/// インスタンス単位の SRT データ
/// </summary>
struct InstanceSRT
{
    Vector3 scale = {1.0f, 1.0f, 1.0f};       // スケール
    Vector3 rotation = {0.0f, 0.0f, 0.0f};    // 回転
    Vector3 translation = {0.0f, 0.0f, 0.0f}; // 移動
    bool isActive = true;                     // 描画フラグ
};

/// <summary>
/// スプライト登録時の初期設定
/// </summary>
struct SpriteTransform
{
    Vector2 position = {0.0f, 0.0f};          // 位置
    Vector4 color = {1.0f, 1.0f, 1.0f, 1.0f}; // 色
    Vector2 anchorPoint = {0.0f, 0.0f};       // アンカーポイント
    bool isFlipX = false;                     // 左右反転フラグ
    bool isFlipY = false;                     // 上下反転フラグ
    uint32_t instanceCount = 1;               // インスタンス数

    /// <summary>
    /// デフォルトコンストラクタ
    /// </summary>
    SpriteTransform() = default;

    /// <summary>
    /// パラメータ付きコンストラクタ
    /// </summary>
    SpriteTransform(Vector2 pos, Vector4 col = {1.0f, 1.0f, 1.0f, 1.0f},
                    Vector2 anchor = {0.0f, 0.0f}, bool flipX = false, bool flipY = false, uint32_t count = 1)
        : position(pos), color(col), anchorPoint(anchor), isFlipX(flipX), isFlipY(flipY), instanceCount(count) {}
};

/// <summary>
/// 文字から作った画像の作成設定
/// </summary>
struct TextSpriteSource
{
    std::string text;                                // 文章（空なら未設定）
    std::string font;                                // フォントのファイル名
    bool outlineEnabled = false;                     // 縁取りを付けるか
    float outlineThickness = 2.0f;                   // 縁取りの太さ(px)
    Vector4 outlineColor = {0.0f, 0.0f, 0.0f, 1.0f}; // 縁取りの色
};

/// <summary>
/// スプライトデータ
/// </summary>
struct SpriteData
{
    std::unique_ptr<Sprite> sprite;                          // スプライト本体
    std::string name;                                        // スプライト名
    std::string textureFilePath;                             // テクスチャファイルパス
    std::vector<InstanceSRT> instanceData;                   // インスタンスデータ
    std::function<void(SpriteData &, float)> updateFunction; // カスタム更新関数
    bool isVisible = true;                                   // 表示フラグ
    bool isBackMost = false;                                 // 背面フラグ
    BlendMode blendMode = BlendMode::Normal;                // ブレンドモード
    bool lockAspectRatio = false;                            // アスペクト比維持フラグ
    std::string drawGroup = "UI";                            // 描画グループ（既定は UI レイヤー）
    Vector2 syncedPosition = {0.0f, 0.0f};                   // 先頭インスタンスへ反映済みの基準位置（Sprite::SetPosition の変化検出用）
    bool drawOverBubbles = false;                            // 吹き出しより手前に描くか（UI グループが毎フレーム設定）
    float followTilt = 0.0f;                                 // 付いている吹き出しの傾き(ラジアン。保存しない)
    TextSpriteSource textSource;                             // 文字から作った画像の作成設定

    /// <summary>
    /// コンストラクタ
    /// </summary>
    SpriteData(const std::string &spriteName, const std::string &texturePath, uint32_t instanceCount = 1)
        : name(spriteName), textureFilePath(texturePath), instanceData(instanceCount) {}
};

/// <summary>
/// スプライトの登録・更新・描画・保存を管理するシングルトン
/// </summary>
class SpriteManager
{
  public:
    /// ===================================================
    /// public method
    /// ===================================================

    /// <summary>
    /// シングルトンインスタンスを取得
    /// </summary>
    static SpriteManager *GetInstance()
    {
        static SpriteManager instance;
        return &instance;
    }

    /// <summary>
    /// スプライトを登録
    /// </summary>
    void RegisterSprite(const std::string &name, const std::string &textureFilePath, const SpriteTransform &transform = SpriteTransform());

    /// <summary>
    /// スプライトを削除
    /// </summary>
    void UnregisterSprite(const std::string &name);

    /// <summary>
    /// すべてのスプライトを描画（吹き出しより手前に描く物を除く）
    /// </summary>
    void DrawAll();

    /// <summary>
    /// 吹き出しより手前に描くスプライトを描画（吹き出しの後に呼ぶ）
    /// </summary>
    void DrawOverBubbles();

    /// <summary>
    /// 外部所有スプライトを描画リストに追加（非所有登録）
    /// </summary>
    void Register(Sprite *sprite);

    /// <summary>
    /// 外部所有スプライトを描画リストから削除
    /// </summary>
    void Unregister(Sprite *sprite);

    /// <summary>
    /// すべてのスプライトを更新
    /// </summary>
    void UpdateAll(float deltaTime);

    /// <summary>
    /// ImGui更新処理
    /// </summary>
    void UpdateImGui();

    /// <summary>
    /// スプライト作成モーダルを表示
    /// </summary>
    void ShowSpriteCreationModal() { showSpriteCreationModal_ = true; }

    /// <summary>
    /// スプライト作成モーダルを描画
    /// </summary>
    void DrawSpriteCreationModal();

    /// <summary>
    /// スプライトマネージャーUIを描画
    /// </summary>
    void DrawSpriteManager();

    /// <summary>
    /// 終了処理
    /// </summary>
    void Finalize();

    /// ===================================================
    /// Getter
    /// ===================================================
    SpriteData *GetSprite(const std::string &name);
    std::string GetTextureFilePath(const std::string &name);
    std::vector<SpriteData *> GetAllSprites();

    /// ===================================================
    /// Setter
    /// ===================================================
    void SetInstanceSRT(const std::string &name, uint32_t index, const InstanceSRT &srt);
    void SetInstanceScale(const std::string &name, uint32_t index, const Vector3 &scale);
    void SetInstanceRotation(const std::string &name, uint32_t index, const Vector3 &rotation);
    void SetInstanceTranslation(const std::string &name, uint32_t index, const Vector3 &translation);
    void SetInstanceActive(const std::string &name, uint32_t index, bool isActive);
    InstanceSRT *GetInstanceSRT(const std::string &name, uint32_t index);
    void SetSpriteVisible(const std::string &name, bool visible);
    void SetSpriteBackMost(const std::string &name, bool isBackMost);
    void SetSpritePosition(const std::string &name, const Vector2 &position);
    void SetSpriteSize(const std::string &name, const Vector2 &size);
    void SetSpriteColor(const std::string &name, const Vector4 &color);
    void SetTextureFilePath(const std::string &name, const std::string &textureFilePath);
    void SetUpdateFunction(const std::string &name, std::function<void(SpriteData &, float)> updateFunc);
    void SetSaveFolder(const std::string &folderName);
    void SetSpriteBlendMode(const std::string &name, BlendMode blendMode);

    /// <summary>
    /// 保存先フォルダのスプライトを全保存
    /// </summary>
    void SaveAllSprites();

    /// <summary>
    /// 保存先フォルダのスプライトを全読み込み（所有スプライトを置き換え）
    /// </summary>
    void LoadAllSprites();

    /// <summary>
    /// 全スプライトを破棄
    /// </summary>
    void Clear();

    /// <summary>
    /// 指定フォルダのスプライトを全読み込み（保存先もそのフォルダに変更）
    /// </summary>
    /// <param name="folderName">jsons/Sprites 内のフォルダ名</param>
    void LoadFolder(const std::string &folderName);

    /// <summary>
    /// 所有スプライト（RegisterSprite した物）だけを全削除
    /// </summary>
    void RemoveOwnedSprites();

    /// <summary>
    /// 登録済みの名前と重ならないスプライト名を作成（重なったら _1, _2 … と連番）
    /// </summary>
    /// <param name="baseName">付けたい名前</param>
    /// <returns>std::string: 一意な名前</returns>
    std::string MakeUniqueSpriteName(const std::string &baseName);

    /// <summary>
    /// スプライトを複製して元の1つ手前へ配置（少しずらして配置）
    /// </summary>
    /// <param name="name">複製元の名前</param>
    /// <returns>SpriteData*: 複製した物（元が無ければ nullptr）</returns>
    SpriteData *DuplicateSprite(const std::string &name);

    /// <summary>
    /// 描画順を移動（手前ほど後から描画）
    /// </summary>
    /// <param name="name">動かすスプライト</param>
    /// <param name="toIndex">移動先の描画順（0 が一番奥。範囲外は端に丸める）</param>
    void MoveDrawOrder(const std::string &name, int toIndex);

#ifdef USE_IMGUI
    /// <summary>
    /// 全所有スプライトの編集可能状態を JSON に変換（Undo 用。"__order" は描画順）
    /// </summary>
    /// <returns>nlohmann::json: 状態JSON</returns>
    nlohmann::json CaptureUndoState();

    /// <summary>
    /// CaptureUndoState の状態（差分可）を適用（Undo 用。null は削除、存在しない名前は再生成）
    /// </summary>
    /// <param name="state">適用する状態JSON</param>
    void RestoreUndoState(const nlohmann::json &state);
#endif // USE_IMGUI

  private:
    /// ===================================================
    /// private method
    /// ===================================================
    SpriteManager() = default;
    ~SpriteManager() = default;
    SpriteManager(const SpriteManager &) = delete;
    SpriteManager &operator=(const SpriteManager &) = delete;
    void SaveDrawOrder();
    void LoadDrawOrder();
    SpriteData *FindSpriteByName(const std::string &name);
    int FindSpriteIndex(const std::string &name);
    void UpdateSpriteInstances(SpriteData *spriteData);
#ifdef USE_IMGUI
    /// <summary>
    /// 指定インスタンスの translation をギズモの操作対象に登録し直し（登録先は gizmoBound_ で追跡）
    /// </summary>
    void SyncGizmoTarget(SpriteData *spriteData, int instanceIndex);

  public:
    /// <summary>
    /// シーンへドロップした画像をスプライトとして配置（名前は画像のファイル名、基準点は中央。Undo に積む）
    /// </summary>
    /// <param name="texturePath">images ルートからの相対パス</param>
    /// <param name="position">置く位置（仮想解像度のピクセル座標）</param>
    void PlaceSpriteFromEditor(const std::string &texturePath, const Vector2 &position);

  private:
    // ---- エディタUI（SpriteManagerImGui.cpp）----

    /// <summary>
    /// 登録して Undo 履歴へ積み、一覧とシーンで選択（エディタからの生成はすべてここを経由）
    /// </summary>
    void RegisterSpriteFromEditor(const std::string &name, const std::string &texturePath,
                                  const SpriteTransform &transform);

    /// <summary>
    /// 一覧（描画順。上が手前）
    /// </summary>
    void DrawSpriteList();

    /// <summary>
    /// 選択中スプライトの詳細
    /// </summary>
    void DrawSpriteDetails(SpriteData *spriteData);

    /// <summary>
    /// 詳細の「配置」（位置・拡大・回転・インスタンス）
    /// </summary>
    void DrawSpritePlacement(SpriteData *spriteData);

    /// <summary>
    /// 詳細の「見た目」（サイズ・色・基準点・反転・ブレンド）
    /// </summary>
    void DrawSpriteAppearance(SpriteData *spriteData);

    /// <summary>
    /// 詳細の「UV」
    /// </summary>
    void DrawSpriteUV(SpriteData *spriteData);

    /// <summary>
    /// 詳細の「エフェクト」（ポストエフェクトの有無・解像度・一覧）
    /// </summary>
    void DrawSpriteEffect(SpriteData *spriteData);

    /// <summary>
    /// 詳細の「文字」（文章・フォント・縁取りを変えて画像を作り直し）
    /// </summary>
    void DrawSpriteText(SpriteData *spriteData);

    /// <summary>
    /// 保存・読み込み
    /// </summary>
    void DrawSpriteFileSection();

    /// <summary>
    /// 生成ダイアログの入力内容
    /// </summary>
    struct CreationForm
    {
        std::string name;          // スプライト名
        std::string autoName;      // 画像から自動で付けた名前（手で書き換えたかの判定用）
        std::string lastTexture;   // 名前を付けたときの画像
        SpriteTransform transform; // 位置・色・基準点など
    };
    CreationForm creation_{};
    bool creationNeedsReset_ = true;      // 次に開いたとき入力を初期値へ戻すか
    std::string selectedName_;            // 一覧で選択中のスプライト
    std::string lastGizmoPick_;           // シーンで最後に掴んだスプライト（一覧へ反映済みか）
    std::unordered_map<std::string, int> selectedInstance_; // スプライトごとの編集中インスタンス
    std::string listFilter_;              // 一覧の絞り込み
    std::string textEditName_;            // 「文字」で編集中のスプライト名
    TextSpriteSource textEdit_;           // 「文字」の入力内容
    TextSpriteSource textEditLoaded_;     // 「文字」の入力欄へ読み込んだ設定
#endif // USE_IMGUI

  private:
    /// ===================================================
    /// private variables
    /// ===================================================
    std::vector<std::unique_ptr<SpriteData>> sprites_; // スプライトリスト
    std::vector<Sprite *> externalSprites_;            // 外部所有スプライトリスト（非所有）
    bool showSpriteCreationModal_ = false;             // 作成モーダル表示フラグ
    std::string texturePath_ = "";                     // テクスチャパス
    std::string saveFolder_ = "Sprite";                // 保存先フォルダ（シーン開始時にシーン名へ変更）
#ifdef USE_IMGUI
    std::unordered_map<std::string, Vector3 *> gizmoBound_; // ギズモに登録中の平行移動ポインタ（スプライト名 → instanceData 内アドレス）
#endif // USE_IMGUI
};
} // namespace Hagine
