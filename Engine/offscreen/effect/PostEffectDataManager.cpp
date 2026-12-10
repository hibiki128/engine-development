#include "PostEffectDataManager.h"
#include <utility/debug/imgui/widget/ImGuiNotification.h>

namespace Hagine {
void PostEffectDataManager::Initialize(PostEffectChain *chain, DirectXCommon *pDxCommon)
{
    pChain_ = chain;
    pDxCommon_ = pDxCommon;
}

void PostEffectDataManager::SaveData(const std::string &fileName) const
{
    // 呼び出しごとに指定ファイル名でDataHandlerを生成する
    auto dataHandler = std::make_unique<DataHandler>("OffScreen", fileName);
    SaveTo(dataHandler.get());
    dataHandler->Flush();
    ImGuiNotification::Post("ポストエフェクトデータを保存しました: " + fileName, {0.2f, 0.8f, 0.2f, 1.0f});
}

void PostEffectDataManager::LoadData(const std::string &fileName)
{
    auto dataHandler = std::make_unique<DataHandler>("OffScreen", fileName);

    // 読み込み結果をループ後に1度だけ通知する
    if (LoadFrom(dataHandler.get()))
    {
        ImGuiNotification::Post("ポストエフェクトデータを読み込みました: " + fileName, {0.2f, 0.8f, 0.8f, 1.0f});
    }
    else
    {
        ImGuiNotification::Post("パスが見つかりません: " + fileName, {0.8f, 0.2f, 0.2f, 1.0f});
    }
}

json PostEffectDataManager::ToJson() const
{
    DataHandler handler(json::object());
    SaveTo(&handler);
    return handler.GetJson();
}

void PostEffectDataManager::FromJson(const json &source)
{
    DataHandler handler(source);
    LoadFrom(&handler);
}

void PostEffectDataManager::SaveTo(DataHandler *pHandler) const
{
    const auto &slots = pChain_->GetSlots();

    for (int i = 0; i < PostEffectChain::kMaxSlots; ++i)
    {
        const std::string prefix = "slot" + std::to_string(i) + "_";
        const auto &slot = slots[i];

        pHandler->Save<bool>(prefix + "occupied", slot.occupied);

        if (!slot.occupied)
        {
            continue;
        }

        pHandler->Save<bool>(prefix + "enabled", slot.enabled);
        pHandler->Save<std::string>(prefix + "name", slot.name);
        pHandler->Save<int>(prefix + "shaderMode", static_cast<int>(slot.params->GetMode()));

        // エフェクト固有パラメータをプレフィックス付きで保存
        slot.params->Save(pHandler, prefix + "param_");
    }
}

bool PostEffectDataManager::LoadFrom(DataHandler *pHandler)
{
    pChain_->Clear();

    // 1件以上のスロットが正常に読み込まれたかのフラグ
    bool anyLoaded = false;

    for (int i = 0; i < PostEffectChain::kMaxSlots; ++i)
    {
        const std::string prefix = "slot" + std::to_string(i) + "_";

        const bool occupied = pHandler->Load<bool>(prefix + "occupied", false);
        if (!occupied)
        {
            continue; // 未使用スロットはスキップ
        }

        const bool enabled = pHandler->Load<bool>(prefix + "enabled", true);
        const std::string name = pHandler->Load<std::string>(prefix + "name", "");
        const ShaderMode mode = static_cast<ShaderMode>(pHandler->Load<int>(prefix + "shaderMode", 0));

        const int resultSlot = pChain_->AddEffect(mode, name, pDxCommon_, i);
        if (resultSlot == -1)
        {
            continue;
        }

        pChain_->SetEnabled(resultSlot, enabled);

        IPostEffectParams *params = pChain_->GetParams(resultSlot);
        if (params)
        {
            params->Load(pHandler, prefix + "param_");
        }

        anyLoaded = true;
    }
    return anyLoaded;
}
} // namespace Hagine
