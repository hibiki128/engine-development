#pragma once
#include "DirectXTex/DirectXTex.h"
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Hagine {
namespace TextureDiskCache {

/// <summary>
/// 保存した画像の種類
/// </summary>
enum class Variant
{
    Raw,        // 展開とミップマップ作成のみ
    Compressed, // BC7 圧縮
};

/// <summary>
/// 画像ファイルの中身を展開してミップマップを作成
/// </summary>
/// <param name="bytes">ファイルの中身</param>
/// <param name="size">バイト数</param>
/// <param name="isDDS">DDS ファイルか</param>
/// <param name="outImage">展開結果</param>
HRESULT Decode(const uint8_t *bytes, size_t size, bool isDDS, DirectX::ScratchImage &outImage);

/// <summary>
/// BC7 圧縮の対象の画像か（models フォルダの画像）
/// </summary>
/// <param name="filePath">images ルートからの相対パス</param>
bool IsCompressionTarget(const std::string &filePath);

/// <summary>
/// BC7 に圧縮できる画像か
/// </summary>
bool CanCompress(const DirectX::TexMetadata &metadata);

/// <summary>
/// 前回の展開結果を読み込み
/// </summary>
/// <param name="contentHash">元ファイルの中身のハッシュ</param>
/// <param name="sourceSize">元ファイルのバイト数</param>
/// <param name="variant">保存した画像の種類</param>
/// <param name="outImage">読み込み結果</param>
/// <returns>読み込めたか</returns>
bool Load(uint64_t contentHash, uint64_t sourceSize, Variant variant, DirectX::ScratchImage &outImage);

/// <summary>
/// 展開結果を保存
/// </summary>
/// <returns>保存できたか</returns>
bool Save(uint64_t contentHash, uint64_t sourceSize, Variant variant, const DirectX::ScratchImage &image);

/// <summary>
/// 別スレッドでの BC7 圧縮と保存
/// </summary>
class Compressor
{
  public:
    /// <summary>
    /// デストラクタ（スレッドを停止）
    /// </summary>
    ~Compressor();

    /// <summary>
    /// 圧縮する画像を追加
    /// </summary>
    /// <param name="contentHash">ファイルの中身のハッシュ</param>
    /// <param name="bytes">ファイルの中身</param>
    void Enqueue(uint64_t contentHash, std::vector<uint8_t> &&bytes);

    /// <summary>
    /// 残りの依頼を破棄してスレッドを停止（処理中の1枚は完了まで待機）
    /// </summary>
    void Stop();

  private:
    /// <summary>
    /// 圧縮の依頼
    /// </summary>
    struct Request
    {
        uint64_t contentHash = 0;   // ファイルの中身のハッシュ
        std::vector<uint8_t> bytes; // ファイルの中身
    };

    /// <summary>
    /// 依頼を順に処理（スレッドの本体）
    /// </summary>
    void Run();

    std::thread thread_;                // 圧縮スレッド
    std::mutex mutex_;                  // 依頼の排他
    std::condition_variable condition_; // 依頼の到着の通知
    std::deque<Request> requests_;      // 未処理の依頼
    bool stopping_ = false;             // 停止の指示
};

} // namespace TextureDiskCache
} // namespace Hagine
