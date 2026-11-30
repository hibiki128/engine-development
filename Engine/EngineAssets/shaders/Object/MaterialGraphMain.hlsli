// マテリアルグラフの生成コードが最後に取り込む本体。
// 生成コード側でリソースの宣言・gGraph・EvaluateGraph を済ませてから include する。
// ライティングは Object3d.PS.hlsl と同じ式で、アルベドとアルファと自己発光だけグラフから受け取る。

PixelShaderOutput main(VertexShaderOutput input)
{
    // カメラに近い物は網目状に抜いて透けさせる
    if (CameraFadeDiscard(gMaterial.cameraFade, input.position.xy))
    {
        discard;
    }

    const GraphResult graph = EvaluateGraph(input);
    const float3 albedo = graph.baseColor;
    const float alpha = graph.alpha;

    PixelShaderOutput output;
    output.color = float4(0.0f, 0.0f, 0.0f, alpha);

    // 影
    float shadowFactor = 1.0f;
    if (gShadowData.enabled != 0)
    {
        float3 projCoord = input.shadowCoord.xyz / input.shadowCoord.w;
        float2 shadowUV = projCoord.xy * float2(0.5f, -0.5f) + 0.5f;
        if (shadowUV.x >= 0.0f && shadowUV.x <= 1.0f &&
            shadowUV.y >= 0.0f && shadowUV.y <= 1.0f &&
            projCoord.z >= 0.0f && projCoord.z <= 1.0f)
        {
            const float ndotl = saturate(dot(normalize(input.normal), -normalize(gDirectionalLight.direction)));
            float shadow = SampleShadowSoft(gShadowMap, gShadowSampler, shadowUV, projCoord.z, ndotl,
                                            gShadowData.bias, gShadowData.normalBias,
                                            gShadowData.softness, gShadowData.sampleCount,
                                            gShadowData.mapSize, input.position.xy);
            shadowFactor = lerp(1.0f - gShadowData.strength, 1.0f, shadow);
        }
    }

    const bool lit = gGraph.settings.x >= 0.5f && gMaterial.enableLighting != 0;
    if (lit)
    {
        // 両面ライティング
        float3 viewDir = normalize(gCamera.worldPosition - input.worldPosition);
        float3 N = normalize(input.normal);
        if (dot(N, viewDir) < 0.0f)
        {
            N = -N;
        }

        if (gToon.enabled >= 0.5f && gMaterial.enableToon != 0)
        {
            // トゥーン
            float3 toonColor = float3(0.0f, 0.0f, 0.0f);
            float mainBand = 0.0f;
            if (gDirectionalLight.active != 0)
            {
                toonColor += ToonMainLight(albedo, N, normalize(-gDirectionalLight.direction), viewDir,
                                           gDirectionalLight.color.rgb, gDirectionalLight.intensity,
                                           shadowFactor, gMaterial.shininess, gToon, mainBand);
            }
            for (int pi = 0; pi < min(gPointLights.count, MAX_POINT_LIGHTS); pi++)
            {
                PointLight pointLight = gPointLights.lights[pi];
                if (pointLight.active == 0)
                {
                    continue;
                }
                float3 toLight = pointLight.position - input.worldPosition;
                float dist = length(toLight);
                float3 lightDir = toLight / max(dist, 1e-6f);
                float factor = pow(saturate(-dist / pointLight.radius + 1.0f), pointLight.decay);
                toonColor += ToonAddLight(albedo, N, lightDir, viewDir, pointLight.color.rgb,
                                          pointLight.intensity, factor, gMaterial.shininess, gToon);
            }
            for (int si = 0; si < min(gSpotLights.count, MAX_SPOT_LIGHTS); si++)
            {
                SpotLight spotLight = gSpotLights.lights[si];
                if (spotLight.active == 0)
                {
                    continue;
                }
                float3 spotDirOnSurface = normalize(input.worldPosition - spotLight.position);
                float cosAngle = dot(spotDirOnSurface, spotLight.direction);
                float falloff = saturate((cosAngle - spotLight.cosAngle) / (1.0f - spotLight.cosAngle));
                float dist = length(spotLight.position - input.worldPosition);
                float attenuation = pow(saturate(-dist / spotLight.distance + 1.0f), spotLight.decay);
                toonColor += ToonAddLight(albedo, N, -spotDirOnSurface, viewDir, spotLight.color.rgb,
                                          spotLight.intensity, attenuation * falloff, gMaterial.shininess, gToon);
            }
            toonColor += ToonRimLight(N, viewDir, mainBand, gToon);
            float3 reflectedVector = reflect(-viewDir, N);
            toonColor += gEngironmentTexture.Sample(gSampler, reflectedVector).rgb * gMaterial.environmentCoefficient;
            output.color.rgb = toonColor;
        }
        else
        {
            // 平行光源
            if (gDirectionalLight.active != 0)
            {
                const float3 L = normalize(-gDirectionalLight.direction);
                const float NdotL = dot(N, L);
                const float halfLambert = pow(NdotL * 0.5f + 0.5f, 2.0f);
                if (gDirectionalLight.HalfLambert != 0)
                {
                    output.color.rgb += albedo * gDirectionalLight.color.rgb * halfLambert * gDirectionalLight.intensity * shadowFactor;
                }
                else if (gDirectionalLight.BlinnPhong != 0)
                {
                    const float3 halfVector = normalize(L + viewDir);
                    const float specular = pow(saturate(dot(N, halfVector)), gMaterial.shininess);
                    const float3 diffuse = albedo * gDirectionalLight.color.rgb * halfLambert * gDirectionalLight.intensity;
                    const float3 specularColor = gDirectionalLight.color.rgb * gDirectionalLight.intensity * specular;
                    output.color.rgb += (diffuse + specularColor) * shadowFactor;
                }
            }

            // 点光源
            for (int i = 0; i < min(gPointLights.count, MAX_POINT_LIGHTS); i++)
            {
                PointLight pointLight = gPointLights.lights[i];
                if (pointLight.active == 0)
                {
                    continue;
                }
                float3 lightDir = pointLight.position - input.worldPosition;
                const float distance = length(lightDir);
                lightDir = normalize(lightDir);
                const float NdotL = dot(N, lightDir);
                const float factor = pow(saturate(-distance / pointLight.radius + 1.0f), pointLight.decay);
                if (pointLight.HalfLambert != 0)
                {
                    const float cosTerm = pow(NdotL * 0.5f + 0.5f, 2.0f);
                    output.color.rgb += albedo * pointLight.color.rgb * cosTerm * pointLight.intensity * factor;
                }
                else if (pointLight.BlinnPhong != 0)
                {
                    const float3 diffuse = albedo * pointLight.color.rgb * max(NdotL, 0.0f) * pointLight.intensity;
                    const float3 halfVector = normalize(lightDir + viewDir);
                    const float specular = pow(saturate(dot(N, halfVector)), gMaterial.shininess);
                    const float3 specularColor = pointLight.color.rgb * pointLight.intensity * specular;
                    output.color.rgb += (diffuse + specularColor) * factor;
                }
            }

            // スポットライト
            for (int j = 0; j < min(gSpotLights.count, MAX_SPOT_LIGHTS); j++)
            {
                SpotLight spotLight = gSpotLights.lights[j];
                if (spotLight.active == 0)
                {
                    continue;
                }
                const float3 spotDirOnSurface = normalize(input.worldPosition - spotLight.position);
                const float cosAngle = dot(spotDirOnSurface, spotLight.direction);
                const float falloff = saturate((cosAngle - spotLight.cosAngle) / (1.0f - spotLight.cosAngle));
                const float distance = length(spotLight.position - input.worldPosition);
                const float attenuation = pow(saturate(-distance / spotLight.distance + 1.0f), spotLight.decay);
                const float NdotL = max(dot(N, -spotDirOnSurface), 0.0f);
                if (spotLight.HalfLambert != 0)
                {
                    const float cosTerm = pow(NdotL * 0.5f + 0.5f, 2.0f);
                    output.color.rgb += albedo * spotLight.color.rgb * spotLight.intensity * attenuation * falloff * cosTerm;
                }
                if (spotLight.BlinnPhong != 0)
                {
                    const float3 diffuse = albedo * spotLight.color.rgb * NdotL * spotLight.intensity;
                    const float3 halfVector = normalize(-spotDirOnSurface + viewDir);
                    const float specular = pow(saturate(dot(N, halfVector)), gMaterial.shininess);
                    const float3 specularColor = spotLight.color.rgb * spotLight.intensity * specular;
                    output.color.rgb += (diffuse + specularColor) * attenuation * falloff;
                }
            }

            // 環境マッピング
            const float3 reflectedVector = reflect(-viewDir, N);
            output.color.rgb += gEngironmentTexture.Sample(gSampler, reflectedVector).rgb * gMaterial.environmentCoefficient;
        }
    }
    else
    {
        output.color.rgb = albedo * shadowFactor;
    }

    // 自己発光（グラフの出力＋マテリアルの発光の強さ）
    output.color.rgb += graph.emissive + albedo * gMaterial.emissiveStrength;
    output.color.a = alpha;

    if (alpha <= gGraph.settings.y)
    {
        discard;
    }
    return output;
}
