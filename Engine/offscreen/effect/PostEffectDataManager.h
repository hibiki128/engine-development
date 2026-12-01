#pragma once
#include "data/DataHandler.h"
#include "PostEffectChain.h"
#include <memory>
#include <string>

/// @brief スロットベースのエフェクトチェーンのセーブ/ロードを担当
namespace Hagine {
class PostEffectDataManager
{
  public:
    /// @brief エフェクトチェーンとDirectXCommonへのポインタを受け取り初期化する
    void Initialize(PostEffectChain *chain, DirectXCommon *pDxCommon);

    /// @brief 指定ファイル名でエフェクトチェーンの状態を保存する
    void SaveData(const std::string &fileName) const;

    /// @brief 指定ファイル名からエフェクトチェーンの状態を復元する
    void LoadData(const std::string &fileName);

    /// <summary>
    /// エフェクトチェーンの状態を JSON にする（シーンファイルへ埋め込む用）
    /// </summary>
    json ToJson() const;

    /// <summary>
    /// JSON からエフェクトチェーンの状態を戻す
    /// </summary>
    /// <param name="source">ToJson で作った JSON</param>
    void FromJson(const json &source);

  private:
    /// @brief 入れ物へ書き込む
    void SaveTo(DataHandler *pHandler) const;

    /// @brief 入れ物から読み込む
    /// @return 1件以上読み込めたら true
    bool LoadFrom(DataHandler *pHandler);

    PostEffectChain *pChain_ = nullptr;
    DirectXCommon *pDxCommon_ = nullptr;
};
} // namespace Hagine
