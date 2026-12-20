#include "Material.h"
#include "graphics/pipeline/PipelineManager.h"

#include "fstream"
#include <asset/AssetReport.h>
#include <cstring>
#include <graphics/srv/SrvManager.h>
#include <graphics/texture/TextureManager.h>

namespace Hagine {
void Material::Initialize() {
    pDxCommon_ = DirectXCommon::GetInstance();
    CreateMaterial();
}

void Material::LoadTexture() {
    // テクスチャの読み込み
    TextureManager::GetInstance()->LoadTexture(materialData_.textureFilePath);
    materialData_.textureIndex = TextureManager::GetInstance()->GetTextureIndexByFilePath(materialData_.textureFilePath);
}

void Material::PrimitiveInitialize(const PrimitiveType &type) {
    materialData_.color = PrimitiveModel::GetInstance()->GetPrimitiveData(type).color;
    materialData_.uvTransform = PrimitiveModel::GetInstance()->GetPrimitiveData(type).uvMatrix;
    materialData_.textureFilePath = "debug/uvChecker.png";
}

size_t Material::ComputeDrawSignature() const {
    // 定数バッファへ書き込む値とテクスチャを混ぜ込み（color・enableLighting・environmentCoefficient は除外）

    size_t hash = 0;
    auto mix = [&hash](size_t value) {
        // boost::hash_combine と同じ混ぜ方
        hash ^= value + 0x9e3779b9 + (hash << 6) + (hash >> 2);
    };
    auto mixFloat = [&mix](float value) {
        uint32_t bits = 0;
        std::memcpy(&bits, &value, sizeof(bits));
        mix(static_cast<size_t>(bits));
    };

    mix(materialData_.textureIndex);
    mix(GetNormalMapIndex());
    mixFloat(materialData_.shininess);
    mixFloat(materialData_.uvPosition.x);
    mixFloat(materialData_.uvPosition.y);
    mixFloat(materialData_.uvSize.x);
    mixFloat(materialData_.uvSize.y);
    mixFloat(materialData_.uvRotate);
    mix(materialData_.enableNormalMap ? 1u : 0u);
    mix(materialData_.enableProceduralNormal ? 1u : 0u);
    mixFloat(materialData_.normalStrength);
    mixFloat(materialData_.proceduralScale);
    mix(materialData_.enableToon ? 1u : 0u);
    return hash;
}

void Material::Draw(const Vector4 color, bool lighting) {
    pMaterialDataGPU_->color = color;
    pMaterialDataGPU_->enableLighting = lighting ? 1 : 0;

    materialData_.uvTransform = MakeAffineMatrix({materialData_.uvSize.x, materialData_.uvSize.y, 1.0f}, {0.0f, 0.0f, materialData_.uvRotate}, {materialData_.uvPosition.x, materialData_.uvPosition.y, 0.0f});
    // UV 行列を毎フレーム GPU へ転送

    pMaterialDataGPU_->uvTransform = materialData_.uvTransform;

    // 法線マッピング関連を毎フレーム反映
    pMaterialDataGPU_->enableNormalMap = materialData_.enableNormalMap ? 1 : 0;
    pMaterialDataGPU_->enableProceduralNormal = materialData_.enableProceduralNormal ? 1 : 0;
    pMaterialDataGPU_->normalStrength = materialData_.normalStrength;
    pMaterialDataGPU_->proceduralScale = materialData_.proceduralScale;
    pMaterialDataGPU_->enableToon = materialData_.enableToon ? 1 : 0;
    pMaterialDataGPU_->emissiveStrength = materialData_.emissiveStrength;
    pMaterialDataGPU_->cameraFade = cameraFade_;

    ID3D12GraphicsCommandList *pCommandList = pDxCommon_->GetCommandList().Get();

    // バインド中のルートシグネチャからレジスタ番号で引く

    const ShaderRootSignature *rootSignature = PipelineManager::GetInstance()->GetCurrentRootSignature();
    assert(rootSignature && "マテリアルを使うパイプラインのルートシグネチャが未生成です");

    pCommandList->SetGraphicsRootConstantBufferView(
        rootSignature->GetCbvIndex(0, D3D12_SHADER_VISIBILITY_PIXEL), materialResource_.Commit());
    SrvManager::GetInstance()->SetGraphicsRootDescriptorTable(
        rootSignature->GetSrvIndex(0, D3D12_SHADER_VISIBILITY_PIXEL), materialData_.textureIndex);
}

void Material::SetTexture(const std::string &texturePath) {
    if (materialData_.textureFilePath == texturePath)
        return;

    // テクスチャを読み込み
    TextureManager::GetInstance()->LoadTexture(texturePath);

    // MaterialData を更新
    materialData_.textureFilePath = texturePath;
    materialData_.textureIndex = TextureManager::GetInstance()->GetTextureIndexByFilePath(texturePath);

    // GPU 側のデータを更新
    UpdateGPUData();
}

void Material::SetEnvironmentCoefficients(float environmentCoefficients) {
    materialData_.environmentCoefficient = environmentCoefficients;
    UpdateGPUData();
}

void Material::SetEmissiveStrength(float strength) {
    materialData_.emissiveStrength = strength;
    UpdateGPUData();
}

MaterialData Material::LoadMaterialTemplateFile(const std::string &directoryPath, const std::string &filename) {
    MaterialData materialData;                          // 構築するMaterialData
    std::string line;                                   // ファイルから読んだ1行
    std::ifstream file(directoryPath + "/" + filename); // ファイルを開く
    if (!file.is_open()) {
        // 開けない場合はテクスチャ無しの白いマテリアル
        AssetReport::Failed("マテリアル", directoryPath + "/" + filename);
    }
    while (std::getline(file, line)) {
        std::string identifier;
        std::istringstream s(line);
        s >> identifier;

        // identifier に応じた処理
        if (identifier == "map_Kd") {
            std::string textureFilename;
            s >> textureFilename;
            // images ルートからの相対パスで保持

            materialData.textureFilePath = textureFilename;
        }
    }

    // テクスチャが張られていない場合の処理
    if (materialData.textureFilePath.empty()) {
        materialData.textureFilePath = "debug/white1x1.png";
    }

    return materialData;
}

void Material::CreateMaterial() {
    // GPU バッファの作成（まとめて確保した領域から切り出し）
    materialResource_.CreateConstant(sizeof(MaterialDataGPU));
    pMaterialDataGPU_ = materialResource_.GetData<MaterialDataGPU>();

    // 初期値設定
    UpdateGPUData();
}

void Material::UpdateGPUData() {
    if (pMaterialDataGPU_) {
        pMaterialDataGPU_->color = materialData_.color;
        pMaterialDataGPU_->enableLighting = materialData_.enableLighting ? 1 : 0;
        pMaterialDataGPU_->uvTransform = materialData_.uvTransform;
        pMaterialDataGPU_->shininess = 32.0f;
        pMaterialDataGPU_->environmentCoefficient = materialData_.environmentCoefficient;
        pMaterialDataGPU_->enableNormalMap = materialData_.enableNormalMap ? 1 : 0;
        pMaterialDataGPU_->enableProceduralNormal = materialData_.enableProceduralNormal ? 1 : 0;
        pMaterialDataGPU_->normalStrength = materialData_.normalStrength;
        pMaterialDataGPU_->proceduralScale = materialData_.proceduralScale;
        pMaterialDataGPU_->enableToon = materialData_.enableToon ? 1 : 0;
        pMaterialDataGPU_->emissiveStrength = materialData_.emissiveStrength;
        pMaterialDataGPU_->cameraFade = cameraFade_;
    }
}

void Material::SetProceduralNormal(bool enable, float scale, float strength) {
    materialData_.enableProceduralNormal = enable;
    materialData_.proceduralScale = scale;
    materialData_.normalStrength = strength;
    UpdateGPUData();
}

void Material::SetNormalMap(const std::string &normalMapPath) {
    if (normalMapPath.empty())
        return;

    // 法線マップを読み込んで有効化
    TextureManager::GetInstance()->LoadTexture(normalMapPath);
    materialData_.normalMapFilePath = normalMapPath;
    materialData_.normalMapIndex = TextureManager::GetInstance()->GetTextureIndexByFilePath(normalMapPath);
    materialData_.hasNormalMapTexture = true;
    materialData_.enableNormalMap = true;
    // 手続き的法線を無効化（テクスチャ法線と排他）
    materialData_.enableProceduralNormal = false;
    UpdateGPUData();
}

void Material::ClearNormalMap() {
    materialData_.normalMapFilePath.clear();
    materialData_.normalMapIndex = 0;
    materialData_.hasNormalMapTexture = false;
    // enableNormalMap は維持（有効なら albedo を法線として流用）
    UpdateGPUData();
}
} // namespace Hagine
