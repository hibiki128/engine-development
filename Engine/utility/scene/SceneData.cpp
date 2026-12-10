#include "SceneData.h"
#include <debug/log/Logger.h>

namespace Hagine {

SceneData *SceneData::GetInstance()
{
    static SceneData instance;
    return &instance;
}

void SceneData::WarnTypeMismatch(const std::string &key) const
{
    Logger::Warn("[SceneData] 「" + key + "」は別の型で保存されています");
}
} // namespace Hagine
