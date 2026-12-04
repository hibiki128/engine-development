#define NOMINMAX
#include "Sprite.h"
#include "SpriteCommon.h"
#include <cassert>
#include <graphics/pipeline/PipelineManager.h>
#include <graphics/texture/TextureManager.h>
#include <MyMath.h>
#include <render/target/SpriteEffect.h>

namespace Hagine {
Sprite::Sprite() = default;

Sprite::~Sprite()
{
    // 確保したのは変換行列用の1つ。**渡すのは予約番号なので -1 する**（+1規約）。
    // 解放は数フレーム後。GPU がまだ前のフレームでこのスロットを読んでいる最中に
    // ディスクリプタを潰すと絵が壊れるため
    if (pSrvManager_)
    {
        for (uint32_t &srvIndex : transformationMatrixSrvIndex_)
        {
            if (srvIndex != 0)
            {
                pSrvManager_->FreeDeferred(srvIndex - 1);
                srvIndex = 0;
            }
        }
    }
}

void Sprite::Initialize(const std::string &textureFilePath, Vector2 position, Vector4 color, Vector2 anchorpoint, bool isFlipX, bool isFlipY)
{
    // 必要なマネージャクラスのインスタンスを取得し、テクスチャを読み込む
    pSpriteCommon_ = SpriteCommon::GetInstance();
    pSrvManager_ = TextureManager::GetInstance()->GetSrvManager();

    fullpath_ = textureFilePath;

    TextureManager::GetInstance()->LoadTexture(fullpath_);

    // 頂点、マテリアル、変換行列の各リソースを作成する
    CreateVertexData();
    CreateMaterial();
    CreateTransformationMatrix();
    SetInstanceCount(1);

    // インスタンス数が1以下の場合は初期の変換行列を算出する
    if (instanceCount_ <= 1)
    {
        Transform transform{
            {size_.x, size_.y, 1.0f},
            {0.0f, 0.0f, rotation_},
            {position_.x, position_.y, 0.0f}};

        Matrix4x4 world = MakeAffineMatrix(transform.scale, transform.rotate, transform.translate);
        Matrix4x4 view = MakeIdentity4x4();
        Matrix4x4 proj = MakeOrthographicMatrix(0.0f, 0.0f, ScreenWidth(), ScreenHeight(), 0.0f, 100.0f);
        Matrix4x4 wvp = world * (view * proj);

        pTransformationMatrixData_[0].World = world;
        pTransformationMatrixData_[0].WVP = wvp;
    }

    // 引数の値をメンバ変数に保持する
    position_ = position;
    pMaterialData_->color = color;
    anchorPoint_ = anchorpoint;
    isFlipX_ = isFlipX;
    isFlipY_ = isFlipY;

    AdjustTextureSize();
}

void Sprite::SetInstanceCount(uint32_t count)
{
    // インスタンス数が制限を超えないようクランプする
    const uint32_t maxInstances = 1000;
    instanceCount_ = std::min(count, maxInstances);
}

void Sprite::SetInstanceTransform(uint32_t index, const TransformationMatrix &transform)
{
    // 指定したインデックスが有効範囲内か確認してから行列をコピーする
    const uint32_t maxInstances = 1000;
    if (index < instanceCount_ && index < maxInstances && pTransformationMatrixData_ != nullptr)
    {
        pTransformationMatrixData_[index] = transform;
    }
}

void Sprite::Update(bool isBackMost, bool useEffect)
{
    // スプライトのアンカーポイントに基づいた頂点座標の範囲を計算する
    float left = 0.0f - anchorPoint_.x;
    float right = 1.0f - anchorPoint_.x;
    float top = 0.0f - anchorPoint_.y;
    float bottom = 1.0f - anchorPoint_.y;

    // 反転設定に応じて座標を入れ替える
    if (isFlipX_)
    {
        std::swap(left, right);
    }
    if (isFlipY_)
    {
        std::swap(top, bottom);
    }

    // テクスチャの正規化UV座標を計算する（ポストエフェクトの結果は全体）
    float tex_left = 0.0f;
    float tex_right = 1.0f;
    float tex_top = 0.0f;
    float tex_bottom = 1.0f;
    if (!useEffect)
    {
        const DirectX::TexMetadata &metadata = TextureManager::GetInstance()->GetMetaData(fullpath_);
        tex_left = textureLeftTop_.x / metadata.width;
        tex_right = (textureLeftTop_.x + textureSize_.x) / metadata.width;
        tex_top = textureLeftTop_.y / metadata.height;
        tex_bottom = (textureLeftTop_.y + textureSize_.y) / metadata.height;
    }

    // 座標とUVデータを書き込む
    pVertexData_[0] = {{left, bottom, 0.0f, 1.0f}, {tex_left, tex_bottom}};
    pVertexData_[1] = {{left, top, 0.0f, 1.0f}, {tex_left, tex_top}};
    pVertexData_[2] = {{right, bottom, 0.0f, 1.0f}, {tex_right, tex_bottom}};
    pVertexData_[3] = {{right, top, 0.0f, 1.0f}, {tex_right, tex_top}};

    // インスタンス数が単体の場合、座標変換行列を再計算して更新する。
    // ただし SpriteManager 所有スプライトは UpdateSpriteInstances が全行列を管理するため
    // ここで上書きしない（上書きするとインスタンス編集が一切反映されなくなる）。
    if (instanceCount_ <= 1 && !useExternalTransforms_)
    {
        Transform transform;
        transform.scale = {size_.x, size_.y, 1.0f};
        transform.rotate = {0.0f, 0.0f, rotation_};
        transform.translate = {
            position_.x,
            position_.y,
            isBackMost ? 10000.0f : 0.0f};

        Matrix4x4 world = MakeAffineMatrix(transform.scale, transform.rotate, transform.translate);
        Matrix4x4 view = MakeIdentity4x4();
        Matrix4x4 proj = MakeOrthographicMatrix(0.0f, 0.0f, ScreenWidth(), ScreenHeight(), 0.0f, 100.0f);
        Matrix4x4 wvp = world * (view * proj);

        pTransformationMatrixData_[0].WVP = wvp;
        pTransformationMatrixData_[0].World = world;
    }

    // UV変換用の行列を作成してマテリアルデータに適用する（ポストエフェクトの結果は単位行列）
    pMaterialData_->uvTransform = useEffect ? MakeIdentity4x4() : GetUVTransform();
}

Matrix4x4 Sprite::GetUVTransform() const
{
    const Vector3 scale = {uvSize_.x, uvSize_.y, 1.0f};
    const Vector3 rotate = {0.0f, 0.0f, uvRotate_};
    const Vector3 translate = {uvPosition_.x, uvPosition_.y, 0.0f};
    return MakeAffineMatrix(scale, rotate, translate);
}

SpriteEffect *Sprite::EnableEffect()
{
    if (!effect_)
    {
        effect_ = std::make_unique<SpriteEffect>(this);
    }
    return effect_.get();
}

void Sprite::DisableEffect()
{
    effect_.reset();
}

void Sprite::Draw(bool isBackMost)
{
    // 描画共通設定を適用し、頂点・インデックス・マテリアル・テクスチャ情報をコマンドリストにセットする
    if (hasBlendMode_)
    {
        pSpriteCommon_->SetBlendMode(blendMode_);
    }
    else
    {
        pSpriteCommon_->DrawCommonSetting();
    }

    // ポストエフェクトの結果があればそれを貼る
    const bool useEffect = effect_ && effect_->HasResult();
    if (effect_)
    {
        effect_->MarkUsed();
    }

    Update(isBackMost, useEffect);

    // 今フレームのバッファへ転送
    vertexBufferView_.BufferLocation = vertexResource_.Commit();
    const D3D12_GPU_VIRTUAL_ADDRESS materialAddress = materialResource_.Commit();
    transformationMatrixResource_.Commit(sizeof(TransformationMatrix) * std::max(instanceCount_, 1u));
    const uint32_t frame = FrameUploadBuffer::GetFrameIndex();

    pSpriteCommon_->GetDxCommon()->GetCommandList()->IASetVertexBuffers(0, 1, &vertexBufferView_);
    pSpriteCommon_->GetDxCommon()->GetCommandList()->IASetIndexBuffer(&indexBufferView_);

    const ShaderRootSignature *rootSignature =
        PipelineManager::GetInstance()->GetReflectedRootSignature(PipelineType::Sprite);
    assert(rootSignature && "スプライトのルートシグネチャが未生成です");

    pSpriteCommon_->GetDxCommon()->GetCommandList()->SetGraphicsRootConstantBufferView(
        rootSignature->GetCbvIndex(0), materialAddress);

    pSrvManager_->SetGraphicsRootDescriptorTable(rootSignature->GetSrvIndex(0), transformationMatrixSrvIndex_[frame]);
    const uint32_t textureSrvIndex = useEffect ? effect_->GetResultSrvIndex()
                                               : TextureManager::GetInstance()->GetTextureIndexByFilePath(fullpath_);
    pSrvManager_->SetGraphicsRootDescriptorTable(rootSignature->GetSrvIndex(1), textureSrvIndex);

    // インデックス描画を実行する
    pSpriteCommon_->GetDxCommon()->GetCommandList()->DrawIndexedInstanced(6, instanceCount_, 0, 0, 0);
}

void Sprite::SetTexturePath(std::string textureFilePath)
{
    // パスを更新し、新しいテクスチャを読み込む
    fullpath_ = textureFilePath;
    TextureManager::GetInstance()->LoadTexture(textureFilePath);
    TextureManager::GetInstance()->GetTextureIndexByFilePath(fullpath_);

    // 変更後テクスチャサイズに合わせる
    AdjustTextureSize();
}

void Sprite::CreateVertexData()
{
    // 頂点バッファ用のリソースを作成し、頂点バッファビューを設定する
    vertexResource_.Create(sizeof(SpriteVertexData) * 6);
    vertexBufferView_.SizeInBytes = sizeof(SpriteVertexData) * 6;
    vertexBufferView_.StrideInBytes = sizeof(SpriteVertexData);

    // 頂点の書き込み先を取得
    pVertexData_ = vertexResource_.GetData<SpriteVertexData>();

    // インデックスバッファ用のリソースを作成し、インデックスバッファビューを設定する
    indexResource_ = pSpriteCommon_->GetDxCommon()->CreateBufferResource(sizeof(uint32_t) * 6);
    indexBufferView_.BufferLocation = indexResource_->GetGPUVirtualAddress();
    indexBufferView_.SizeInBytes = sizeof(uint32_t) * 6;
    indexBufferView_.Format = DXGI_FORMAT_R32_UINT;

    // インデックスを書き込み
    indexResource_->Map(0, nullptr, reinterpret_cast<void **>(&pIndexData_));
    pIndexData_[0] = 0;
    pIndexData_[1] = 1;
    pIndexData_[2] = 2;
    pIndexData_[3] = 1;
    pIndexData_[4] = 3;
    pIndexData_[5] = 2;
}

void Sprite::CreateMaterial()
{
    // マテリアル用リソースを作成しマップ、デフォルトのカラーと単位行列で初期化する
    materialResource_.Create(sizeof(SpriteMaterial));
    pMaterialData_ = materialResource_.GetData<SpriteMaterial>();
    pMaterialData_->color = Vector4(1.0f, 1.0f, 1.0f, 1.0f);
    pMaterialData_->uvTransform = MakeIdentity4x4();
}

void Sprite::CreateTransformationMatrix()
{
    // 最大インスタンス数を考慮した変換行列用のリソースを作成しマップする
    uint32_t maxInstances = 1000;
    transformationMatrixResource_.Create(sizeof(TransformationMatrix) * maxInstances);
    pTransformationMatrixData_ = transformationMatrixResource_.GetData<TransformationMatrix>();

    // 全てのインスタンスの行列を単位行列で初期化する
    for (uint32_t i = 0; i < maxInstances; ++i)
    {
        pTransformationMatrixData_[i].WVP = MakeIdentity4x4();
        pTransformationMatrixData_[i].World = MakeIdentity4x4();
    }

    // SRVマネージャからスロットを確保し、ストラクチャードバッファ用のSRVを作成する
    pSrvManager_ = TextureManager::GetInstance()->GetSrvManager();
    // Initialize を呼び直した場合は前の枠を捨ててから取り直す（上書きすると番号が迷子になる）
    for (uint32_t frame = 0; frame < FrameUploadBuffer::kFrameCount; ++frame)
    {
        uint32_t &srvIndex = transformationMatrixSrvIndex_[frame];
        if (srvIndex != 0)
        {
            pSrvManager_->FreeDeferred(srvIndex - 1);
        }
        srvIndex = pSrvManager_->Allocate() + 1;
        pSrvManager_->CreateSRVforStructuredBuffer(srvIndex, transformationMatrixResource_.GetResource(frame), maxInstances, sizeof(TransformationMatrix));
    }
}

void Sprite::AdjustTextureSize()
{
    // テクスチャのメタデータから画像サイズを取得し、スプライトのサイズをそれに合わせる
    const DirectX::TexMetadata &metadata = TextureManager::GetInstance()->GetMetaData(fullpath_);

    textureSize_.x = static_cast<float>(metadata.width);
    textureSize_.y = static_cast<float>(metadata.height);
    size_ = textureSize_;
}
} // namespace Hagine
