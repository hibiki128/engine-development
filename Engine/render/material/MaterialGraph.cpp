#include "MaterialGraph.h"
#include <algorithm>
#include <array>
#include <format>
#include <functional>
#include <unordered_map>

namespace Hagine {

namespace {
using K = MaterialInputDefault;
constexpr Vector4 kZero = {0.0f, 0.0f, 0.0f, 0.0f};
constexpr Vector4 kOne = {1.0f, 1.0f, 1.0f, 1.0f};
constexpr Vector4 Broadcast(float v) { return {v, v, v, v}; }

/// <summary>
/// 種類ごとの決まりの一覧
/// </summary>
const std::vector<MaterialNodeDesc> &Table()
{
    using T = MaterialNodeType;
    static const std::vector<MaterialNodeDesc> table = {
        {T::Output, "Output", "出力", "出力", {"ベースカラー", "アルファ", "自己発光"}, {kOne, kOne, kZero}, {K::Value, K::Value, K::Value}, {}},
        {T::UV, "UV", "UV", "入力", {}, {}, {}, {"UV"}},
        {T::ScreenUV, "ScreenUV", "画面のUV", "入力", {}, {}, {}, {"UV"}},
        {T::WorldPosition, "WorldPosition", "ワールド座標", "入力", {}, {}, {}, {"座標"}},
        {T::Normal, "Normal", "法線", "入力", {}, {}, {}, {"法線"}},
        {T::ViewDirection, "ViewDirection", "視線の向き", "入力", {}, {}, {}, {"向き"}},
        {T::Time, "Time", "時間", "入力", {}, {}, {}, {"秒"}},
        {T::Float, "Float", "数値", "値", {}, {}, {}, {"値"}, true},
        {T::Vector, "Vector", "ベクトル", "値", {}, {}, {}, {"値"}, true},
        {T::Color, "Color", "色", "値", {}, {}, {}, {"色"}, true},
        {T::Param, "Param", "数値パラメータ", "値", {}, {}, {}, {"値"}, true},
        {T::ColorParam, "ColorParam", "色パラメータ", "値", {}, {}, {}, {"色"}, true},
        {T::MainTexture, "MainTexture", "メインテクスチャ", "テクスチャ", {"UV"}, {kZero}, {K::UV}, {"色", "A"}},
        {T::Texture, "Texture", "テクスチャ", "テクスチャ", {"UV"}, {kZero}, {K::UV}, {"色", "A"}},
        {T::MaterialColor, "MaterialColor", "マテリアルの色", "入力", {}, {}, {}, {"色"}},
        {T::Add, "Add", "足す", "計算", {"A", "B"}, {kZero, kZero}, {K::Value, K::Value}, {"結果"}},
        {T::Subtract, "Subtract", "引く", "計算", {"A", "B"}, {kZero, kZero}, {K::Value, K::Value}, {"結果"}},
        {T::Multiply, "Multiply", "掛ける", "計算", {"A", "B"}, {kOne, kOne}, {K::Value, K::Value}, {"結果"}},
        {T::Divide, "Divide", "割る", "計算", {"A", "B"}, {kOne, kOne}, {K::Value, K::Value}, {"結果"}},
        {T::Lerp, "Lerp", "補間", "計算", {"A", "B", "割合"}, {kZero, kOne, Broadcast(0.5f)}, {K::Value, K::Value, K::Value}, {"結果"}},
        {T::Power, "Power", "べき乗", "計算", {"底", "指数"}, {kOne, Broadcast(2.0f)}, {K::Value, K::Value}, {"結果"}},
        {T::Min, "Min", "小さい方", "計算", {"A", "B"}, {kZero, kZero}, {K::Value, K::Value}, {"結果"}},
        {T::Max, "Max", "大きい方", "計算", {"A", "B"}, {kZero, kZero}, {K::Value, K::Value}, {"結果"}},
        {T::Saturate, "Saturate", "0〜1に収める", "計算", {"値"}, {kZero}, {K::Value}, {"結果"}},
        {T::OneMinus, "OneMinus", "1から引く", "計算", {"値"}, {kZero}, {K::Value}, {"結果"}},
        {T::Abs, "Abs", "絶対値", "計算", {"値"}, {kZero}, {K::Value}, {"結果"}},
        {T::Fraction, "Fraction", "小数部", "計算", {"値"}, {kZero}, {K::Value}, {"結果"}},
        {T::Sin, "Sin", "サイン", "計算", {"値"}, {kZero}, {K::Value}, {"結果"}},
        {T::Cos, "Cos", "コサイン", "計算", {"値"}, {kZero}, {K::Value}, {"結果"}},
        {T::Dot, "Dot", "内積", "ベクトル", {"A", "B"}, {kZero, kZero}, {K::Value, K::Value}, {"結果"}},
        {T::Normalize, "Normalize", "正規化", "ベクトル", {"値"}, {{0.0f, 0.0f, 1.0f, 0.0f}}, {K::Value}, {"結果"}},
        {T::Length, "Length", "長さ", "ベクトル", {"値"}, {kZero}, {K::Value}, {"結果"}},
        {T::Distance, "Distance", "距離", "ベクトル", {"A", "B"}, {kZero, kZero}, {K::Value, K::Value}, {"結果"}},
        {T::Step, "Step", "しきい値", "計算", {"しきい値", "値"}, {Broadcast(0.5f), kZero}, {K::Value, K::Value}, {"結果"}},
        {T::Smoothstep, "Smoothstep", "なめらかなしきい値", "計算", {"始め", "終わり", "値"}, {kZero, kOne, kZero}, {K::Value, K::Value, K::Value}, {"結果"}},
        {T::Split, "Split", "成分に分ける", "ベクトル", {"値"}, {kZero}, {K::Value}, {"R", "G", "B", "A"}},
        {T::Combine, "Combine", "成分をまとめる", "ベクトル", {"R", "G", "B", "A"}, {kZero, kZero, kZero, kOne}, {K::Value, K::Value, K::Value, K::Value}, {"値"}},
        {T::UVScroll, "UVScroll", "UVを流す", "UV", {"UV", "速さ"}, {kZero, {0.1f, 0.0f, 0.0f, 0.0f}}, {K::UV, K::Value}, {"UV"}},
        {T::UVTiling, "UVTiling", "UVの繰り返し", "UV", {"UV", "繰り返し", "ずらし"}, {kZero, {1.0f, 1.0f, 0.0f, 0.0f}, kZero}, {K::UV, K::Value, K::Value}, {"UV"}},
        {T::UVRotate, "UVRotate", "UVの回転", "UV", {"UV", "角度", "中心"}, {kZero, kZero, {0.5f, 0.5f, 0.0f, 0.0f}}, {K::UV, K::Value, K::Value}, {"UV"}},
        {T::Fresnel, "Fresnel", "フレネル", "効果", {"鋭さ"}, {Broadcast(3.0f)}, {K::Value}, {"強さ"}},
        {T::Noise, "Noise", "ノイズ", "効果", {"UV", "細かさ"}, {kZero, Broadcast(8.0f)}, {K::UV, K::Value}, {"値"}},
        {T::Checker, "Checker", "市松模様", "効果", {"UV", "数"}, {kZero, Broadcast(8.0f)}, {K::UV, K::Value}, {"値"}},
        {T::Posterize, "Posterize", "段階化", "効果", {"値", "段数"}, {kZero, Broadcast(4.0f)}, {K::Value, K::Value}, {"結果"}},
    };
    return table;
}

/// <summary>
/// 種類 → 一覧の番号
/// </summary>
const std::array<int, static_cast<size_t>(MaterialNodeType::Count)> &IndexTable()
{
    static const auto index = [] {
        std::array<int, static_cast<size_t>(MaterialNodeType::Count)> result{};
        result.fill(0);
        const auto &table = Table();
        for (int i = 0; i < static_cast<int>(table.size()); ++i)
        {
            result[static_cast<size_t>(table[i].type)] = i;
        }
        return result;
    }();
    return index;
}

/// <summary>
/// 生成コードの頭（リソースの宣言と補助関数）
/// </summary>
constexpr const char *kPreamble = R"(// マテリアルグラフから生成したピクセルシェーダー
#include "Object3d.hlsli"
#include "Toon.hlsli"
#include "../Shadow/ShadowSample.hlsli"

ConstantBuffer<Material> gMaterial : register(b0);
ConstantBuffer<DirectionalLight> gDirectionalLight : register(b1);
ConstantBuffer<Camera> gCamera : register(b2);
ConstantBuffer<PointLights> gPointLights : register(b3);
ConstantBuffer<SpotLights> gSpotLights : register(b4);
ConstantBuffer<ShadowData> gShadowData : register(b5);
ConstantBuffer<ToonSettings> gToon : register(b6);
SamplerState gSampler : register(s0);
SamplerComparisonState gShadowSampler : register(s1);
Texture2D<float4> gTexture : register(t0);
TextureCube<float4> gEngironmentTexture : register(t1);
Texture2D<float> gShadowMap : register(t2);

struct MaterialGraphParams
{
    float4 settings; // x = ライトを当てるか, y = アルファを捨てるしきい値
    float4 time;     // x = 経過秒
    float4 values[64];
};
ConstantBuffer<MaterialGraphParams> gGraph : register(b7);

float4 GraphBroadcast(float v)
{
    return float4(v, v, v, v);
}

// 今描いているカメラの画面上の位置（左上 0、右下 1）
float2 GraphScreenUV(float3 worldPosition)
{
    const float4 clip = mul(float4(worldPosition, 1.0f), gCamera.viewProjection);
    return clip.xy / clip.w * float2(0.5f, -0.5f) + 0.5f;
}

float GraphHash21(float2 p)
{
    p = frac(p * float2(123.34f, 456.21f));
    p += dot(p, p + 45.32f);
    return frac(p.x * p.y);
}

float GraphValueNoise(float2 p)
{
    float2 i = floor(p);
    float2 f = frac(p);
    float2 u = f * f * (3.0f - 2.0f * f);
    float a = GraphHash21(i);
    float b = GraphHash21(i + float2(1.0f, 0.0f));
    float c = GraphHash21(i + float2(0.0f, 1.0f));
    float d = GraphHash21(i + float2(1.0f, 1.0f));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

float GraphChecker(float2 uv, float count)
{
    float2 cell = floor(uv * max(count, 1.0f));
    return fmod(abs(cell.x + cell.y), 2.0f);
}

float2 GraphRotateUV(float2 uv, float angle, float2 center)
{
    float s = sin(angle);
    float c = cos(angle);
    float2 d = uv - center;
    return float2(d.x * c - d.y * s, d.x * s + d.y * c) + center;
}

float3 GraphSafeNormalize(float3 v)
{
    float len = length(v);
    return len > 1e-6f ? v / len : float3(0.0f, 0.0f, 0.0f);
}

struct GraphResult
{
    float3 baseColor;
    float alpha;
    float3 emissive;
};
)";
} // namespace

const MaterialNodeDesc &MaterialGraph::Desc(MaterialNodeType type)
{
    const size_t index = static_cast<size_t>(type) < static_cast<size_t>(MaterialNodeType::Count) ? static_cast<size_t>(type) : 0;
    return Table()[IndexTable()[index]];
}

bool MaterialGraph::FindType(const std::string &id, MaterialNodeType &outType)
{
    for (const MaterialNodeDesc &desc : Table())
    {
        if (id == desc.id)
        {
            outType = desc.type;
            return true;
        }
    }
    return false;
}

void MaterialGraph::FitInputs(MaterialNode &node)
{
    const MaterialNodeDesc &desc = Desc(node.type);
    const size_t count = desc.inputs.size();
    while (node.inputs.size() < count)
    {
        node.inputs.push_back(desc.inputDefaults[node.inputs.size()]);
    }
    node.inputs.resize(count);
}

// -------------------------------------------------------
// 編集
// -------------------------------------------------------

void MaterialGraph::MakeDefault()
{
    nodes_.clear();
    links_.clear();
    nextNodeId_ = 1;
    nextLinkId_ = 1;
    settings_ = {};

    // ノードを足して番号を控える
    const int outputId = AddNode(MaterialNodeType::Output, 420.0f, 80.0f)->id;
    const int textureId = AddNode(MaterialNodeType::MainTexture, 0.0f, 0.0f)->id;
    const int colorId = AddNode(MaterialNodeType::MaterialColor, 0.0f, 160.0f)->id;
    const int multiplyId = AddNode(MaterialNodeType::Multiply, 220.0f, 60.0f)->id;
    Connect(textureId, 0, multiplyId, 0);
    Connect(colorId, 0, multiplyId, 1);
    Connect(multiplyId, 0, outputId, 0);
    Connect(textureId, 1, outputId, 1);
}

MaterialNode *MaterialGraph::AddNode(MaterialNodeType type, float x, float y)
{
    MaterialNode node;
    node.id = nextNodeId_++;
    node.type = type;
    node.x = x;
    node.y = y;
    switch (type)
    {
    case MaterialNodeType::Float:
    case MaterialNodeType::Param:
        node.value = Broadcast(1.0f);
        break;
    case MaterialNodeType::Color:
    case MaterialNodeType::ColorParam:
        node.value = kOne;
        break;
    case MaterialNodeType::Texture:
        node.texture = "debug/white1x1.png";
        break;
    default:
        break;
    }
    if (type == MaterialNodeType::Param || type == MaterialNodeType::ColorParam)
    {
        node.name = std::format("Param{}", node.id);
    }
    FitInputs(node);
    nodes_.push_back(std::move(node));
    return &nodes_.back();
}

void MaterialGraph::RemoveNode(int nodeId)
{
    const MaterialNode *pNode = FindNode(nodeId);
    if (!pNode || pNode->type == MaterialNodeType::Output)
    {
        return;
    }
    std::erase_if(links_, [nodeId](const MaterialLink &link) { return link.fromNode == nodeId || link.toNode == nodeId; });
    std::erase_if(nodes_, [nodeId](const MaterialNode &node) { return node.id == nodeId; });
}

bool MaterialGraph::Reaches(int from, int to) const
{
    if (from == to)
    {
        return true;
    }
    std::vector<int> stack = {from};
    std::vector<int> visited;
    while (!stack.empty())
    {
        const int current = stack.back();
        stack.pop_back();
        if (current == to)
        {
            return true;
        }
        if (std::find(visited.begin(), visited.end(), current) != visited.end())
        {
            continue;
        }
        visited.push_back(current);
        for (const MaterialLink &link : links_)
        {
            if (link.fromNode == current)
            {
                stack.push_back(link.toNode);
            }
        }
    }
    return false;
}

bool MaterialGraph::Connect(int fromNode, int fromPin, int toNode, int toPin)
{
    const MaterialNode *pFrom = FindNode(fromNode);
    const MaterialNode *pTo = FindNode(toNode);
    if (!pFrom || !pTo)
    {
        return false;
    }
    if (fromPin < 0 || fromPin >= static_cast<int>(Desc(pFrom->type).outputs.size()) ||
        toPin < 0 || toPin >= static_cast<int>(Desc(pTo->type).inputs.size()))
    {
        return false;
    }
    // 入力側から辿って出力側へ着くなら輪になる
    if (Reaches(toNode, fromNode))
    {
        return false;
    }
    std::erase_if(links_, [toNode, toPin](const MaterialLink &link) { return link.toNode == toNode && link.toPin == toPin; });
    links_.push_back({nextLinkId_++, fromNode, fromPin, toNode, toPin});
    return true;
}

void MaterialGraph::Disconnect(int linkId)
{
    std::erase_if(links_, [linkId](const MaterialLink &link) { return link.id == linkId; });
}

MaterialNode *MaterialGraph::FindNode(int nodeId)
{
    for (MaterialNode &node : nodes_)
    {
        if (node.id == nodeId)
        {
            return &node;
        }
    }
    return nullptr;
}

const MaterialNode *MaterialGraph::FindNode(int nodeId) const
{
    for (const MaterialNode &node : nodes_)
    {
        if (node.id == nodeId)
        {
            return &node;
        }
    }
    return nullptr;
}

const MaterialLink *MaterialGraph::FindLinkTo(int nodeId, int pin) const
{
    for (const MaterialLink &link : links_)
    {
        if (link.toNode == nodeId && link.toPin == pin)
        {
            return &link;
        }
    }
    return nullptr;
}

// -------------------------------------------------------
// HLSL
// -------------------------------------------------------

Vector4 MaterialGraph::GetSlotValue(const MaterialGraphLayout::ValueSlot &slot) const
{
    const MaterialNode *pNode = FindNode(slot.nodeId);
    if (!pNode)
    {
        return kZero;
    }
    if (slot.input < 0)
    {
        return pNode->value;
    }
    return slot.input < static_cast<int>(pNode->inputs.size()) ? pNode->inputs[slot.input] : kZero;
}

bool MaterialGraph::GenerateHlsl(std::string &outSource, MaterialGraphLayout &outLayout, std::string &outError) const
{
    outLayout = {};
    outError.clear();

    const MaterialNode *pOutput = nullptr;
    for (const MaterialNode &node : nodes_)
    {
        if (node.type == MaterialNodeType::Output)
        {
            pOutput = &node;
            break;
        }
    }
    if (!pOutput)
    {
        outError = "出力ノードがありません";
        return false;
    }

    // 出力から辿って、使うノードを依存順に並べる
    std::vector<int> order;
    std::unordered_map<int, int> state; // 1 = 辿っている途中, 2 = 済み
    std::function<bool(int)> visit = [&](int nodeId) -> bool {
        state[nodeId] = 1;
        const MaterialNode *pNode = FindNode(nodeId);
        if (!pNode)
        {
            return false;
        }
        const size_t inputCount = Desc(pNode->type).inputs.size();
        for (size_t pin = 0; pin < inputCount; ++pin)
        {
            const MaterialLink *pLink = FindLinkTo(nodeId, static_cast<int>(pin));
            if (!pLink)
            {
                continue;
            }
            const int from = pLink->fromNode;
            if (state[from] == 1)
            {
                return false;
            }
            if (state[from] == 0 && !visit(from))
            {
                return false;
            }
        }
        state[nodeId] = 2;
        order.push_back(nodeId);
        return true;
    };
    if (!visit(pOutput->id))
    {
        outError = "つながりが輪になっているか、壊れたつながりがあります";
        return false;
    }

    auto addSlot = [&](int nodeId, int input) -> int {
        outLayout.values.push_back({nodeId, input});
        return static_cast<int>(outLayout.values.size()) - 1;
    };
    auto outputVar = [](int nodeId, int pin) { return std::format("n{}_{}", nodeId, pin); };
    auto inputExpr = [&](const MaterialNode &node, int pin) -> std::string {
        if (const MaterialLink *pLink = FindLinkTo(node.id, pin))
        {
            return outputVar(pLink->fromNode, pLink->fromPin);
        }
        const MaterialNodeDesc &desc = Desc(node.type);
        if (pin < static_cast<int>(desc.inputDefaultKinds.size()) && desc.inputDefaultKinds[pin] == MaterialInputDefault::UV)
        {
            return "uv0";
        }
        return std::format("gGraph.values[{}]", addSlot(node.id, pin));
    };

    std::string body;
    std::string textureDecls;
    for (int nodeId : order)
    {
        const MaterialNode &node = *FindNode(nodeId);
        const std::string o0 = outputVar(node.id, 0);
        auto emit = [&](const std::string &expression) { body += std::format("    float4 {} = {};\n", o0, expression); };
        auto in = [&](int pin) { return inputExpr(node, pin); };

        switch (node.type)
        {
        case MaterialNodeType::Output:
            break;
        case MaterialNodeType::UV:
            emit("uv0");
            break;
        case MaterialNodeType::ScreenUV:
            emit("float4(GraphScreenUV(input.worldPosition), 0.0f, 0.0f)");
            break;
        case MaterialNodeType::WorldPosition:
            emit("float4(input.worldPosition, 1.0f)");
            break;
        case MaterialNodeType::Normal:
            emit("float4(normalize(input.normal), 0.0f)");
            break;
        case MaterialNodeType::ViewDirection:
            emit("float4(normalize(gCamera.worldPosition - input.worldPosition), 0.0f)");
            break;
        case MaterialNodeType::Time:
            emit("gGraph.time.xxxx");
            break;
        case MaterialNodeType::Float:
        case MaterialNodeType::Param:
        {
            const int slot = addSlot(node.id, -1);
            if (node.type == MaterialNodeType::Param)
            {
                outLayout.paramNames.push_back(node.name);
                outLayout.paramSlots.push_back(slot);
            }
            emit(std::format("gGraph.values[{}].xxxx", slot));
            break;
        }
        case MaterialNodeType::Vector:
        case MaterialNodeType::Color:
        case MaterialNodeType::ColorParam:
        {
            const int slot = addSlot(node.id, -1);
            if (node.type == MaterialNodeType::ColorParam)
            {
                outLayout.paramNames.push_back(node.name);
                outLayout.paramSlots.push_back(slot);
            }
            emit(std::format("gGraph.values[{}]", slot));
            break;
        }
        case MaterialNodeType::MainTexture:
            emit(std::format("gTexture.Sample(gSampler, ({}).xy) * input.instanceColor", in(0)));
            body += std::format("    float4 n{}_1 = {}.wwww;\n", node.id, o0);
            break;
        case MaterialNodeType::Texture:
        {
            const int index = static_cast<int>(outLayout.textureNodes.size());
            if (index >= kMaxTextures)
            {
                outError = std::format("テクスチャは {} 枚までです", kMaxTextures);
                return false;
            }
            outLayout.textureNodes.push_back(node.id);
            textureDecls += std::format("Texture2D<float4> gGraphTexture{} : register(t{});\n", index, kFirstTextureRegister + index);
            emit(std::format("gGraphTexture{}.Sample(gSampler, ({}).xy)", index, in(0)));
            body += std::format("    float4 n{}_1 = {}.wwww;\n", node.id, o0);
            break;
        }
        case MaterialNodeType::MaterialColor:
            emit("gMaterial.color");
            break;
        case MaterialNodeType::Add:
            emit(std::format("({} + {})", in(0), in(1)));
            break;
        case MaterialNodeType::Subtract:
            emit(std::format("({} - {})", in(0), in(1)));
            break;
        case MaterialNodeType::Multiply:
            emit(std::format("({} * {})", in(0), in(1)));
            break;
        case MaterialNodeType::Divide:
            emit(std::format("({} / {})", in(0), in(1)));
            break;
        case MaterialNodeType::Lerp:
            emit(std::format("lerp({}, {}, {})", in(0), in(1), in(2)));
            break;
        case MaterialNodeType::Power:
            emit(std::format("pow(abs({}), {})", in(0), in(1)));
            break;
        case MaterialNodeType::Min:
            emit(std::format("min({}, {})", in(0), in(1)));
            break;
        case MaterialNodeType::Max:
            emit(std::format("max({}, {})", in(0), in(1)));
            break;
        case MaterialNodeType::Saturate:
            emit(std::format("saturate({})", in(0)));
            break;
        case MaterialNodeType::OneMinus:
            emit(std::format("(1.0f - {})", in(0)));
            break;
        case MaterialNodeType::Abs:
            emit(std::format("abs({})", in(0)));
            break;
        case MaterialNodeType::Fraction:
            emit(std::format("frac({})", in(0)));
            break;
        case MaterialNodeType::Sin:
            emit(std::format("sin({})", in(0)));
            break;
        case MaterialNodeType::Cos:
            emit(std::format("cos({})", in(0)));
            break;
        case MaterialNodeType::Dot:
            emit(std::format("GraphBroadcast(dot(({}).xyz, ({}).xyz))", in(0), in(1)));
            break;
        case MaterialNodeType::Normalize:
            emit(std::format("float4(GraphSafeNormalize(({}).xyz), 0.0f)", in(0)));
            break;
        case MaterialNodeType::Length:
            emit(std::format("GraphBroadcast(length(({}).xyz))", in(0)));
            break;
        case MaterialNodeType::Distance:
            emit(std::format("GraphBroadcast(distance(({}).xyz, ({}).xyz))", in(0), in(1)));
            break;
        case MaterialNodeType::Step:
            emit(std::format("step({}, {})", in(0), in(1)));
            break;
        case MaterialNodeType::Smoothstep:
            emit(std::format("smoothstep({}, {}, {})", in(0), in(1), in(2)));
            break;
        case MaterialNodeType::Split:
        {
            const std::string source = in(0);
            body += std::format("    float4 n{0}_0 = ({1}).xxxx;\n    float4 n{0}_1 = ({1}).yyyy;\n    float4 n{0}_2 = ({1}).zzzz;\n    float4 n{0}_3 = ({1}).wwww;\n",
                                node.id, source);
            break;
        }
        case MaterialNodeType::Combine:
            emit(std::format("float4(({}).x, ({}).x, ({}).x, ({}).x)", in(0), in(1), in(2), in(3)));
            break;
        case MaterialNodeType::UVScroll:
            emit(std::format("float4(({}).xy + ({}).xy * gGraph.time.x, 0.0f, 0.0f)", in(0), in(1)));
            break;
        case MaterialNodeType::UVTiling:
            emit(std::format("float4(({}).xy * ({}).xy + ({}).xy, 0.0f, 0.0f)", in(0), in(1), in(2)));
            break;
        case MaterialNodeType::UVRotate:
            emit(std::format("float4(GraphRotateUV(({}).xy, ({}).x, ({}).xy), 0.0f, 0.0f)", in(0), in(1), in(2)));
            break;
        case MaterialNodeType::Fresnel:
            emit(std::format("GraphBroadcast(pow(1.0f - saturate(abs(dot(normalize(input.normal), normalize(gCamera.worldPosition - input.worldPosition)))), max(({}).x, 0.0001f)))", in(0)));
            break;
        case MaterialNodeType::Noise:
            emit(std::format("GraphBroadcast(GraphValueNoise(({}).xy * ({}).x))", in(0), in(1)));
            break;
        case MaterialNodeType::Checker:
            emit(std::format("GraphBroadcast(GraphChecker(({}).xy, ({}).x))", in(0), in(1)));
            break;
        case MaterialNodeType::Posterize:
        {
            const std::string steps = in(1);
            emit(std::format("(floor({} * max(({}).x, 1.0f)) / max(({}).x, 1.0f))", in(0), steps, steps));
            break;
        }
        default:
            outError = "知らない種類のノードがあります";
            return false;
        }
    }

    // 出力
    const std::string baseColor = inputExpr(*pOutput, 0);
    const std::string alpha = inputExpr(*pOutput, 1);
    const std::string emissive = inputExpr(*pOutput, 2);

    if (static_cast<int>(outLayout.values.size()) > kMaxValues)
    {
        outError = std::format("値が多すぎます（{} 個まで）", kMaxValues);
        return false;
    }

    outSource = kPreamble;
    outSource += textureDecls;
    outSource += "\nGraphResult EvaluateGraph(VertexShaderOutput input)\n{\n";
    outSource += "    const float4 uv0 = float4(mul(float4(input.texcoord, 0.0f, 1.0f), gMaterial.uvTransform).xy, 0.0f, 0.0f);\n";
    outSource += body;
    outSource += "    GraphResult result;\n";
    outSource += std::format("    result.baseColor = ({}).rgb;\n", baseColor);
    outSource += std::format("    result.alpha = ({}).x;\n", alpha);
    outSource += std::format("    result.emissive = ({}).rgb;\n", emissive);
    outSource += "    return result;\n}\n\n";
    outSource += "#include \"MaterialGraphMain.hlsli\"\n";
    return true;
}

// -------------------------------------------------------
// 保存
// -------------------------------------------------------

json MaterialGraph::ToJson() const
{
    json root = json::object();
    root["format"] = "HagineMaterialGraph";
    root["version"] = 1;
    root["settings"] = {{"lighting", settings_.lighting}, {"alphaClip", settings_.alphaClip}};
    root["nextNodeId"] = nextNodeId_;
    root["nextLinkId"] = nextLinkId_;

    json nodes = json::array();
    for (const MaterialNode &node : nodes_)
    {
        json n = json::object();
        n["id"] = node.id;
        n["type"] = Desc(node.type).id;
        n["x"] = node.x;
        n["y"] = node.y;
        n["value"] = node.value;
        n["inputs"] = node.inputs;
        if (!node.name.empty())
        {
            n["name"] = node.name;
        }
        if (!node.texture.empty())
        {
            n["texture"] = node.texture;
        }
        nodes.push_back(std::move(n));
    }
    root["nodes"] = std::move(nodes);

    json links = json::array();
    for (const MaterialLink &link : links_)
    {
        links.push_back({{"id", link.id}, {"fromNode", link.fromNode}, {"fromPin", link.fromPin}, {"toNode", link.toNode}, {"toPin", link.toPin}});
    }
    root["links"] = std::move(links);
    return root;
}

void MaterialGraph::FromJson(const json &source)
{
    nodes_.clear();
    links_.clear();
    settings_ = {};
    nextNodeId_ = 1;
    nextLinkId_ = 1;
    if (!source.is_object())
    {
        MakeDefault();
        return;
    }

    if (const auto settings = source.find("settings"); settings != source.end() && settings->is_object())
    {
        settings_.lighting = settings->value("lighting", settings_.lighting);
        settings_.alphaClip = settings->value("alphaClip", settings_.alphaClip);
    }

    if (const auto nodes = source.find("nodes"); nodes != source.end() && nodes->is_array())
    {
        for (const json &n : *nodes)
        {
            MaterialNodeType type{};
            if (!FindType(n.value("type", std::string()), type))
            {
                continue;
            }
            MaterialNode node;
            node.id = n.value("id", 0);
            node.type = type;
            node.x = n.value("x", 0.0f);
            node.y = n.value("y", 0.0f);
            if (n.contains("value"))
            {
                node.value = n["value"].get<Vector4>();
            }
            if (n.contains("inputs") && n["inputs"].is_array())
            {
                for (const json &input : n["inputs"])
                {
                    node.inputs.push_back(input.get<Vector4>());
                }
            }
            node.name = n.value("name", std::string());
            node.texture = n.value("texture", std::string());
            FitInputs(node);
            nextNodeId_ = (std::max)(nextNodeId_, node.id + 1);
            nodes_.push_back(std::move(node));
        }
    }

    if (const auto links = source.find("links"); links != source.end() && links->is_array())
    {
        for (const json &l : *links)
        {
            MaterialLink link;
            link.id = l.value("id", 0);
            link.fromNode = l.value("fromNode", 0);
            link.fromPin = l.value("fromPin", 0);
            link.toNode = l.value("toNode", 0);
            link.toPin = l.value("toPin", 0);
            if (FindNode(link.fromNode) && FindNode(link.toNode))
            {
                nextLinkId_ = (std::max)(nextLinkId_, link.id + 1);
                links_.push_back(link);
            }
        }
    }

    nextNodeId_ = (std::max)(nextNodeId_, source.value("nextNodeId", 1));
    nextLinkId_ = (std::max)(nextLinkId_, source.value("nextLinkId", 1));

    // 出力ノードは必ず1つ
    const bool hasOutput = std::any_of(nodes_.begin(), nodes_.end(), [](const MaterialNode &n) { return n.type == MaterialNodeType::Output; });
    if (!hasOutput)
    {
        AddNode(MaterialNodeType::Output, 420.0f, 80.0f);
    }
}

} // namespace Hagine
