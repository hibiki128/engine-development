#pragma once
#include "d3d12.h"
#include "wrl.h"
#include <cstddef>
#include <cstdint>
#include <memory>

namespace Hagine {

/// <summary>
/// フレームごとに切り替えて使うアップロードバッファ
/// </summary>
class FrameUploadBuffer
{
  public:
    static constexpr uint32_t kFrameCount = 2; // 同時に進めるフレーム数

    /// <summary>
    /// フレーム数分のバッファと書き込み先を確保
    /// </summary>
    /// <param name="sizeInBytes">1フレーム分のバイト数</param>
    void Create(size_t sizeInBytes);

    /// <summary>
    /// まとめて確保した領域からフレーム数分を切り出して確保（GPU アドレスでのみ参照するバッファ用）
    /// </summary>
    /// <param name="sizeInBytes">1フレーム分のバイト数（上限を超える場合は Create と同じ）</param>
    void CreateConstant(size_t sizeInBytes);

    /// <summary>
    /// バッファと書き込み先を解放
    /// </summary>
    void Reset();

    /// <summary>
    /// 書き込み先を取得（フレームをまたいで同じアドレス）
    /// </summary>
    template <class T>
    T *GetData() const
    {
        return reinterpret_cast<T *>(cpuData_.get());
    }

    /// <summary>
    /// 書き込み内容を今フレームのバッファへ転送
    /// </summary>
    /// <param name="sizeInBytes">先頭から転送するバイト数（0 で全体）</param>
    /// <returns>今フレームのバッファの GPU アドレス</returns>
    D3D12_GPU_VIRTUAL_ADDRESS Commit(size_t sizeInBytes = 0) const;

    /// <summary>
    /// 書き込み内容の一部を今フレームのバッファへ転送
    /// </summary>
    /// <param name="offset">転送を始めるバイト位置</param>
    /// <param name="sizeInBytes">転送するバイト数</param>
    /// <returns>今フレームのバッファの先頭の GPU アドレス</returns>
    D3D12_GPU_VIRTUAL_ADDRESS CommitRange(size_t offset, size_t sizeInBytes) const;

    /// <summary>
    /// 書き込み内容が変わったことを記録（CommitIfDirty 用）
    /// </summary>
    void MarkDirty() { ++version_; }

    /// <summary>
    /// 今フレームのバッファが最新でないときだけ全体を転送
    /// </summary>
    /// <returns>今フレームのバッファの GPU アドレス</returns>
    D3D12_GPU_VIRTUAL_ADDRESS CommitIfDirty() const;

    /// <summary>
    /// 今フレームのバッファを取得（CreateConstant で確保した物は対象外）
    /// </summary>
    ID3D12Resource *GetResource() const;

    /// <summary>
    /// 指定フレームのバッファを取得（CreateConstant で確保した物は対象外）
    /// </summary>
    ID3D12Resource *GetResource(uint32_t frame) const;

    size_t GetSize() const { return size_; }      // 1フレーム分のバイト数
    bool IsCreated() const { return size_ != 0; } // 確保済みか

    /// <summary>
    /// 今フレームの番号を取得
    /// </summary>
    static uint32_t GetFrameIndex();

    /// <summary>
    /// 解放待ちの切り出し領域のうち GPU が使い終わった物を再利用可能にする（毎フレーム1回）
    /// </summary>
    static void EndFrame();

    /// <summary>
    /// まとめて確保した領域を全て解放（デバイスの解放前）
    /// </summary>
    static void ReleasePool();

  private:
    /// <summary>
    /// CreateConstant で切り出した領域（破棄時に解放待ちへ移動）
    /// </summary>
    struct PooledSlots;

    Microsoft::WRL::ComPtr<ID3D12Resource> resources_[kFrameCount]; // フレームごとのバッファ
    std::byte *mapped_[kFrameCount] = {};                            // フレームごとの書き込み位置
    D3D12_GPU_VIRTUAL_ADDRESS gpuAddress_[kFrameCount] = {};         // フレームごとの GPU アドレス
    std::shared_ptr<PooledSlots> pooledSlots_;                       // 切り出した領域
    std::shared_ptr<std::byte[]> cpuData_;                           // CPU 側の書き込み先
    size_t size_ = 0;                                                // 1フレーム分のバイト数
    uint64_t version_ = 1;                                           // 書き込み内容の版
    mutable uint64_t slotVersion_[kFrameCount] = {};                 // フレームごとのバッファが持つ版
};

} // namespace Hagine
