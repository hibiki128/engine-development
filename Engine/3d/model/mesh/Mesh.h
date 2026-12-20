#pragma once
#include "wrl.h"
#include <model/ModelStructs.h>
#include <primitive/PrimitiveModel.h>
#include <d3d12.h>

namespace Hagine {
class DirectXCommon;

/// <summary>
/// 頂点・インデックスバッファを管理するメッシュ（静的・動的・GPU 書き込みの3種類）
/// </summary>
class Mesh
{
  public:
    /// ===================================================
    /// public method
    /// ===================================================

    /// <summary>
    /// 静的メッシュとして初期化（頂点・インデックスは GPU 側のみに保持）
    /// </summary>
    /// <param name="data">転送するメッシュデータ</param>
    void Initialize(const MeshData &data);

    /// <summary>
    /// 同じファイルから作成済みの GPU バッファを共有して初期化
    /// </summary>
    /// <param name="vertexResource">共有する頂点バッファ</param>
    /// <param name="indexResource">共有するインデックスバッファ</param>
    /// <param name="vertexCount">頂点数</param>
    /// <param name="indexCount">インデックス数</param>
    void InitializeShared(Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource, Microsoft::WRL::ComPtr<ID3D12Resource> indexResource,
                          uint32_t vertexCount, uint32_t indexCount);

    /// <summary>
    /// 共有元の頂点バッファを取得
    /// </summary>
    const Microsoft::WRL::ComPtr<ID3D12Resource> &GetVertexResource() const { return vertexResource_; }

    /// <summary>
    /// 共有元のインデックスバッファを取得
    /// </summary>
    const Microsoft::WRL::ComPtr<ID3D12Resource> &GetIndexResource() const { return indexResource_; }

    /// <summary>
    /// 動的メッシュとして初期化（中身は Rebuild で設定）
    /// </summary>
    /// <param name="vertexCapacity">確保する頂点数</param>
    /// <param name="indexCapacity">確保するインデックス数</param>
    void InitializeDynamic(uint32_t vertexCapacity, uint32_t indexCapacity);

    /// <summary>
    /// 動的メッシュの中身を差し替え（1フレームに1回まで、容量不足時は確保し直し）
    /// </summary>
    /// <param name="data">新しいメッシュデータ（ムーブ）</param>
    void Rebuild(MeshData &&data);

    /// <summary>
    /// コンピュートシェーダーが頂点を書き込むメッシュとして初期化
    /// </summary>
    /// <param name="maxVertexCount">確保する頂点数の上限（3の倍数へ切り下げ）</param>
    void InitializeGpuWritable(uint32_t maxVertexCount);

    /// <summary>
    /// プリミティブの頂点・インデックスを meshData_ へ設定
    /// </summary>
    /// <param name="type">プリミティブタイプ</param>
    void PrimitiveInitialize(const PrimitiveType &type);

    /// <summary>
    /// 形状パラメータ指定でプリミティブの頂点・インデックスを meshData_ へ設定
    /// </summary>
    void PrimitiveInitialize(const PrimitiveType &type, const PrimitiveParams &params);

    /// <summary>
    /// Getter
    /// </summary>
    MeshData &GetMeshData() { return meshData_; }
    const MeshData &GetMeshData() const { return meshData_; }
    D3D12_VERTEX_BUFFER_VIEW GetVertexBufferView() { return vertexBufferView_; }
    D3D12_INDEX_BUFFER_VIEW GetIndexBufferView() { return indexBufferView_; }
    uint32_t GetIndexCount() const { return indexCount_; }
    uint32_t GetVertexCount() const { return vertexCount_; }
    bool IsDynamic() const { return isDynamic_; }
    bool IsGpuWritable() const { return isGpuWritable_; }
    ID3D12Resource *GetGpuVertexResource() const { return vertexResource_.Get(); }

  private:
    /// ===================================================
    /// private method
    /// ===================================================

    /// <summary>
    /// 頂点バッファ作成
    /// </summary>
    /// <param name="vertices">転送する頂点</param>
    void CreateVertexData(const std::vector<VertexData> &vertices);

    /// <summary>
    /// インデックスバッファ作成
    /// </summary>
    /// <param name="indices">転送するインデックス</param>
    void CreateIndexResource(const std::vector<uint32_t> &indices);

    /// <summary>
    /// 動的メッシュ用のバッファを確保し直し（既存の中身は破棄）
    /// </summary>
    void AllocateDynamicBuffers(uint32_t vertexCapacity, uint32_t indexCapacity);

  private:
    /// ===================================================
    /// private variables
    /// ===================================================

    static constexpr uint32_t kDynamicBufferCount = 2; // 動的メッシュのバッファ数（DXCommandList::kFrameCount と同数）

    DirectXCommon *pDxCommon_ = nullptr; // DirectX共通クラス
    MeshData meshData_;                  // 動的メッシュ・プリミティブ作成時の CPU 側データ

    uint32_t vertexCount_ = 0; // 描画する頂点数
    uint32_t indexCount_ = 0;  // 描画するインデックス数

    // 頂点バッファ
    Microsoft::WRL::ComPtr<ID3D12Resource> vertexResource_ = nullptr; // バッファリソース
    D3D12_VERTEX_BUFFER_VIEW vertexBufferView_{};                     // バッファビュー

    // インデックスバッファ
    Microsoft::WRL::ComPtr<ID3D12Resource> indexResource_ = nullptr; // バッファリソース
    uint32_t *pIndexData_ = nullptr;                                 // データポインタ
    D3D12_INDEX_BUFFER_VIEW indexBufferView_{};                      // バッファビュー

    // 動的メッシュ用
    bool isDynamic_ = false;                                                             // 動的メッシュか
    bool isGpuWritable_ = false;                                                         // GPU が中身を書くメッシュか
    uint32_t dynamicSlot_ = 0;                                                           // 次に書き込むスロット
    uint32_t vertexCapacity_ = 0;                                                        // 確保済みの頂点数
    uint32_t indexCapacity_ = 0;                                                         // 確保済みのインデックス数
    Microsoft::WRL::ComPtr<ID3D12Resource> dynamicVertexResource_[kDynamicBufferCount]; // スロットごとの頂点バッファ
    VertexData *pDynamicVertexData_[kDynamicBufferCount] = {};                           // スロットごとの頂点の書き込み先
    Microsoft::WRL::ComPtr<ID3D12Resource> dynamicIndexResource_[kDynamicBufferCount];  // スロットごとのインデックスバッファ
    uint32_t *pDynamicIndexData_[kDynamicBufferCount] = {};                              // スロットごとのインデックスの書き込み先
};
} // namespace Hagine
