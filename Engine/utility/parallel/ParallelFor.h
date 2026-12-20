#pragma once
#include <cstddef>
#include <functional>

namespace Hagine {

/// <summary>
/// 0 から count-1 までの処理を複数のスレッドで分担して実行し、全て終わるまで待機
/// </summary>
/// <param name="count">処理の件数</param>
/// <param name="task">1件分の処理（引数は件の番号）</param>
void ParallelFor(size_t count, const std::function<void(size_t)> &task);

} // namespace Hagine
