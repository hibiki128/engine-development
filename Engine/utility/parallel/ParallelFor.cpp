#include "ParallelFor.h"
#include <atomic>
#include <objbase.h>
#include <thread>
#include <vector>

namespace Hagine {

void ParallelFor(size_t count, const std::function<void(size_t)> &task)
{
    if (count == 0)
    {
        return;
    }

    // スレッド数（論理コア数と件数の小さい方）
    const size_t hardwareThreads = (std::max)(std::thread::hardware_concurrency(), 1u);
    const size_t threadCount = (std::min)(count, hardwareThreads);

    std::atomic<size_t> nextIndex{0};
    auto worker = [&]() {
        // WIC 用に COM を初期化
        const HRESULT comResult = CoInitializeEx(nullptr, COINIT_MULTITHREADED);

        // 未処理の件を順に取得して実行
        for (size_t index = nextIndex.fetch_add(1); index < count; index = nextIndex.fetch_add(1))
        {
            task(index);
        }

        if (SUCCEEDED(comResult))
        {
            CoUninitialize();
        }
    };

    // 呼び出し元のスレッドも処理に参加
    std::vector<std::thread> threads;
    threads.reserve(threadCount - 1);
    for (size_t i = 1; i < threadCount; ++i)
    {
        threads.emplace_back(worker);
    }
    worker();

    for (std::thread &thread : threads)
    {
        thread.join();
    }
}

} // namespace Hagine
