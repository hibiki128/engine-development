// SSAO のならし（深度差の大きい相手を除外した平均）

#define BLUR_GROUP_SIZE 8
#define BLUR_MAX_RADIUS 4
#define BLUR_TILE_SIZE (BLUR_GROUP_SIZE + BLUR_MAX_RADIUS * 2)

Texture2D<float> gAmbientOcclusion : register(t0);
Texture2D<float> gDepth : register(t1);
RWTexture2D<float> gOutput : register(u0);

struct SsaoBlurParameters
{
    uint2 screenSize;     // 描画解像度
    int radius;           // ならす範囲（ピクセル）
    float depthThreshold; // 混ぜる相手の深度差の上限
};
ConstantBuffer<SsaoBlurParameters> gBlur : register(b0);

groupshared float gsAmbientOcclusion[BLUR_TILE_SIZE * BLUR_TILE_SIZE]; // タイルと周囲の遮蔽（画面外は負）
groupshared float gsDepth[BLUR_TILE_SIZE * BLUR_TILE_SIZE];            // タイルと周囲の深度

[numthreads(BLUR_GROUP_SIZE, BLUR_GROUP_SIZE, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID,
          uint3 groupId : SV_GroupID,
          uint3 groupThreadId : SV_GroupThreadID,
          uint groupIndex : SV_GroupIndex)
{
    // タイルと周囲を共有メモリへ読み込み
    const int2 tileOrigin = int2(groupId.xy) * BLUR_GROUP_SIZE - BLUR_MAX_RADIUS;
    for (uint i = groupIndex; i < BLUR_TILE_SIZE * BLUR_TILE_SIZE; i += BLUR_GROUP_SIZE * BLUR_GROUP_SIZE)
    {
        const int2 texel = tileOrigin + int2(i % BLUR_TILE_SIZE, i / BLUR_TILE_SIZE);
        const bool inside = texel.x >= 0 && texel.y >= 0 &&
                            texel.x < (int)gBlur.screenSize.x && texel.y < (int)gBlur.screenSize.y;
        gsAmbientOcclusion[i] = inside ? gAmbientOcclusion.Load(int3(texel, 0)) : -1.0f;
        gsDepth[i] = inside ? gDepth.Load(int3(texel, 0)) : 0.0f;
    }
    GroupMemoryBarrierWithGroupSync();

    const uint2 pixel = dispatchThreadId.xy;
    if (pixel.x >= gBlur.screenSize.x || pixel.y >= gBlur.screenSize.y)
    {
        return;
    }

    const int2 local = int2(groupThreadId.xy) + BLUR_MAX_RADIUS;
    const int centerIndex = local.y * BLUR_TILE_SIZE + local.x;
    const float centerDepth = gsDepth[centerIndex];
    const int radius = clamp(gBlur.radius, 0, BLUR_MAX_RADIUS);

    float sum = 0.0f;
    float weightSum = 0.0f;

    for (int y = -radius; y <= radius; ++y)
    {
        for (int x = -radius; x <= radius; ++x)
        {
            const int index = (local.y + y) * BLUR_TILE_SIZE + (local.x + x);
            const float ambientOcclusion = gsAmbientOcclusion[index];
            // 画面外は除外
            if (ambientOcclusion < 0.0f)
            {
                continue;
            }

            // 深度差の大きい相手は除外
            if (abs(gsDepth[index] - centerDepth) > gBlur.depthThreshold)
            {
                continue;
            }

            sum += ambientOcclusion;
            weightSum += 1.0f;
        }
    }

    gOutput[pixel] = (weightSum > 0.0f) ? (sum / weightSum) : gsAmbientOcclusion[centerIndex];
}
