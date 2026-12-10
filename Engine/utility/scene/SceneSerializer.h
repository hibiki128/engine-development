#pragma once
#include <nlohmann/json_fwd.hpp>
#include <string>
#include <vector>

namespace Hagine {

/// <summary>
/// シーンファイル（jsons/Scenes/シーン名.json）の保存と読み込み（オブジェクト・光源・親子付け・パーティクル・カメラ・グループ・描画テクスチャ・イベント）
/// </summary>
class SceneSerializer
{
  public:
    /// <summary>
    /// ファイル形式のバージョン
    /// </summary>
    static constexpr int kVersion = 1;

    /// <summary>
    /// インスタンスを取得
    /// </summary>
    static SceneSerializer *GetInstance();

    /// ===================================================
    /// ファイル
    /// ===================================================

    /// <summary>
    /// 今の配置をシーンファイルへ保存（置き換え前の内容は「シーン名.json.bak」に1世代保存）
    /// </summary>
    /// <param name="sceneName">シーン名（ファイル名に使えない文字は _ に置換）</param>
    /// <param name="keepStartPose">エディタで動かしていない物をシーン開始時の姿勢で保存するか</param>
    /// <returns>bool: 保存できたら true</returns>
    bool Save(const std::string &sceneName, bool keepStartPose = true);

    /// <summary>
    /// シーンファイルのカメラだけを今の内容で書き換え
    /// </summary>
    /// <param name="sceneName">シーン名</param>
    /// <returns>bool: 保存できたら true</returns>
    bool SaveCameras(const std::string &sceneName);

    /// <summary>
    /// シーンファイルの描画テクスチャだけを今の内容で書き換え
    /// </summary>
    /// <param name="sceneName">シーン名</param>
    /// <returns>bool: 保存できたら true</returns>
    bool SaveRenderTextures(const std::string &sceneName);

    /// <summary>
    /// シーンファイルを読み込み、所有オブジェクトを置き換え（ゲーム側のオブジェクトは対象外）
    /// </summary>
    /// <param name="sceneName">シーン名</param>
    /// <returns>bool: 読み込めたら true</returns>
    bool Load(const std::string &sceneName);

    /// <summary>
    /// シーンファイルがあるときだけ読み込み
    /// </summary>
    /// <param name="sceneName">シーン名</param>
    /// <returns>bool: 読み込んだら true</returns>
    bool LoadIfExists(const std::string &sceneName);

    /// <summary>
    /// シーンファイルの1項目を取得
    /// </summary>
    /// <param name="sceneName">シーン名</param>
    /// <param name="key">項目名</param>
    /// <returns>nlohmann::json: 項目の中身（ファイルか項目が無ければ null）</returns>
    nlohmann::json LoadPart(const std::string &sceneName, const std::string &key) const;

    /// <summary>
    /// シーンファイルがあるか
    /// </summary>
    bool Exists(const std::string &sceneName) const;

    /// <summary>
    /// 保存済みのシーン名の一覧（名前順）
    /// </summary>
    std::vector<std::string> ListScenes() const;

    /// <summary>
    /// シーンファイルの実パス
    /// </summary>
    static std::string FilePath(const std::string &sceneName);

    /// <summary>
    /// 今動いているシーンの名前
    /// </summary>
    static std::string CurrentSceneName();

    /// <summary>
    /// 今のシーン用の保存フォルダ（jsons ルートからの相対。"Camera" なら "Camera/シーン名"）
    /// </summary>
    /// <param name="category">保存物の種類のフォルダ名</param>
    static std::string SceneDataFolder(const std::string &category);

    /// <summary>
    /// 読み込み元のフォルダ（今のシーンのフォルダに無ければ種類のフォルダ）
    /// </summary>
    /// <param name="category">保存物の種類のフォルダ名</param>
    /// <param name="fileName">拡張子なしのファイル名</param>
    static std::string SceneDataReadFolder(const std::string &category, const std::string &fileName);

    /// ===================================================
    /// エディタ
    /// ===================================================

    /// <summary>
    /// 今のシーンへ上書き保存（保存ダイアログで選んだスプライト・UIアニメーションも保存）
    /// </summary>
    /// <param name="keepStartPose">エディタで動かしていない物をシーン開始時の姿勢で保存するか</param>
    void SaveCurrentScene(bool keepStartPose = true);

    /// <summary>
    /// 確認を出してから今のシーンへ上書き保存（Ctrl+S）
    /// </summary>
    void RequestSaveCurrentScene();

#ifdef USE_IMGUI
    /// <summary>
    /// 保存ダイアログを開く
    /// </summary>
    void OpenSaveDialog();

    /// <summary>
    /// 読み込みダイアログを開く
    /// </summary>
    void OpenLoadDialog();

    /// <summary>
    /// ダイアログを描画（毎フレーム、ウィンドウの外から呼ぶ）
    /// </summary>
    void DrawImGui();
#endif // USE_IMGUI

  private:
    SceneSerializer() = default;
    ~SceneSerializer() = default;
    SceneSerializer(const SceneSerializer &) = delete;
    SceneSerializer &operator=(const SceneSerializer &) = delete;

    /// <summary>
    /// 読み込みの本体
    /// </summary>
    /// <param name="sceneName">シーン名</param>
    /// <param name="notify">結果をトーストで知らせるか</param>
    bool LoadInternal(const std::string &sceneName, bool notify);

    /// <summary>
    /// シーンファイルの1項目だけを書き換え（他の項目は維持）
    /// </summary>
    /// <param name="sceneName">シーン名</param>
    /// <param name="key">項目名</param>
    /// <param name="value">書く中身</param>
    /// <param name="label">知らせに出す名前</param>
    /// <returns>bool: 保存できたら true</returns>
    bool SavePart(const std::string &sceneName, const std::string &key, const nlohmann::json &value, const std::string &label);

#ifdef USE_IMGUI
    /// <summary>
    /// 保存ダイアログの中身
    /// </summary>
    void DrawSaveDialog();

    /// <summary>
    /// 読み込みダイアログの中身
    /// </summary>
    void DrawLoadDialog();

    /// <summary>
    /// 保存ダイアログの保存対象オブジェクト一覧（所有オブジェクトを階層順に表示）
    /// </summary>
    void DrawSaveTargetList();

    /// <summary>
    /// 読み込みダイアログのファイル一覧を作り直し
    /// </summary>
    void RefreshLoadList();

    /// <summary>
    /// 読み込みダイアログの1行分
    /// </summary>
    struct SceneFileInfo
    {
        std::string sceneName;
        int objectCount = -1; // オブジェクト数（読めなければ -1）
        std::string modified; // 更新日時（表示用）
    };

    bool requestOpenSave_ = false;
    bool requestOpenLoad_ = false;
    std::string saveNameBuffer_;
    std::vector<SceneFileInfo> loadList_;
    int loadSelected_ = -1;
    bool loadSprites_ = true;
    bool loadUIAnimation_ = true;
#endif // USE_IMGUI

    bool saveSprites_ = true;     // シーンと一緒にスプライトを保存するか
    bool saveUIAnimation_ = true; // シーンと一緒にUIアニメーションを保存するか
};
} // namespace Hagine
