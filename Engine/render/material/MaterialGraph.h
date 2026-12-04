#pragma once
#include <cstdint>
#include <data/DataHandler.h>
#include <string>
#include <type/Vector4.h>
#include <vector>

namespace Hagine {

/// <summary>
/// マテリアルグラフのノードの種類
/// </summary>
enum class MaterialNodeType
{
    Output,        // 出力
    UV,            // メッシュのUV
    ScreenUV,      // 画面のUV
    WorldPosition, // ワールド座標
    Normal,        // 法線
    ViewDirection, // 視線の向き
    Time,          // 経過時間
    Float,         // 数値
    Vector,        // ベクトル
    Color,         // 色
    Param,         // 数値パラメータ（コードから変えられる）
    ColorParam,    // 色パラメータ（コードから変えられる）
    MainTexture,   // マテリアルのテクスチャ
    Texture,       // テクスチャ
    MaterialColor, // マテリアルの色
    Add,           // 足す
    Subtract,      // 引く
    Multiply,      // 掛ける
    Divide,        // 割る
    Lerp,          // 補間
    Power,         // べき乗
    Min,           // 小さい方
    Max,           // 大きい方
    Saturate,      // 0〜1に収める
    OneMinus,      // 1から引く
    Abs,           // 絶対値
    Fraction,      // 小数部
    Sin,           // サイン
    Cos,           // コサイン
    Dot,           // 内積
    Normalize,     // 正規化
    Length,        // 長さ
    Distance,      // 距離
    Step,          // しきい値
    Smoothstep,    // なめらかなしきい値
    Split,         // 成分に分ける
    Combine,       // 成分をまとめる
    UVScroll,      // UVを流す
    UVTiling,      // UVの繰り返しとずらし
    UVRotate,      // UVの回転
    Fresnel,       // フレネル（縁ほど強い）
    Noise,         // ノイズ
    Checker,       // 市松模様
    Posterize,     // 段階化
    Count,
};

/// <summary>
/// 入力ピンがつながっていないときの値の種類
/// </summary>
enum class MaterialInputDefault
{
    Value, // ノードに持たせた値
    UV,    // メッシュのUV
};

/// <summary>
/// ノードの種類ごとの決まり（名前・ピン・分類）
/// </summary>
struct MaterialNodeDesc
{
    MaterialNodeType type;                              // 種類
    const char *id;                                     // 保存用の名前
    const char *label;                                  // 表示名
    const char *category;                               // 分類
    std::vector<const char *> inputs;                   // 入力ピン
    std::vector<Vector4> inputDefaults;                 // 入力ピンの既定値
    std::vector<MaterialInputDefault> inputDefaultKinds; // 入力ピンの既定値の種類
    std::vector<const char *> outputs;                  // 出力ピン
    bool hasValue = false;                              // ノード自体が値を持つか（数値・色など）
};

/// <summary>
/// ノード1つ
/// </summary>
struct MaterialNode
{
    int id = 0;                                // 番号（1〜）
    MaterialNodeType type = MaterialNodeType::Float; // 種類
    float x = 0.0f;                            // キャンバス上の位置
    float y = 0.0f;
    Vector4 value = {0.0f, 0.0f, 0.0f, 0.0f};  // ノード自体の値
    std::vector<Vector4> inputs;               // つながっていない入力ピンの値
    std::string name;                          // パラメータ名
    std::string texture;                       // テクスチャ（images ルートからの相対）
};

/// <summary>
/// ノード同士のつながり（出力 → 入力）
/// </summary>
struct MaterialLink
{
    int id = 0;       // 番号（1〜）
    int fromNode = 0; // 出力側のノード
    int fromPin = 0;  // 出力ピンの番号
    int toNode = 0;   // 入力側のノード
    int toPin = 0;    // 入力ピンの番号
};

/// <summary>
/// グラフ全体の設定
/// </summary>
struct MaterialGraphSettings
{
    bool lighting = true;   // ライトを当てるか
    float alphaClip = 0.0f; // この値以下のアルファを捨てる
};

/// <summary>
/// HLSL を作ったときの値の置き場所（定数バッファの何番目に何を入れるか）
/// </summary>
struct MaterialGraphLayout
{
    /// <summary>
    /// 値1つの出どころ
    /// </summary>
    struct ValueSlot
    {
        int nodeId = 0;  // ノード
        int input = -1;  // 入力ピンの番号（-1 ならノード自体の値）
    };

    std::vector<ValueSlot> values;        // 定数バッファの values[] の並び
    std::vector<int> textureNodes;        // テクスチャの並び（t8〜）のノード
    std::vector<std::string> paramNames;  // パラメータ名（values と同じ番号の物だけ）
    std::vector<int> paramSlots;          // パラメータ名ごとの values[] の番号
};

/// <summary>
/// ノードをつないで作るマテリアル（HLSL のピクセルシェーダーにして描く）
/// </summary>
class MaterialGraph
{
  public:
    static constexpr int kMaxValues = 64;   // 定数バッファに置ける値の数
    static constexpr int kMaxTextures = 8;  // テクスチャの数
    static constexpr int kFirstTextureRegister = 8; // テクスチャの最初のレジスタ（t8）

    /// <summary>
    /// 種類ごとの決まり
    /// </summary>
    static const MaterialNodeDesc &Desc(MaterialNodeType type);

    /// <summary>
    /// 保存用の名前から種類を引く
    /// </summary>
    /// <param name="id">保存用の名前</param>
    /// <param name="outType">種類</param>
    /// <returns>見つかれば true</returns>
    static bool FindType(const std::string &id, MaterialNodeType &outType);

    /// <summary>
    /// 新しいグラフの中身（テクスチャ×マテリアルの色 → 出力）にする
    /// </summary>
    void MakeDefault();

    /// <summary>
    /// ノードを足す
    /// </summary>
    /// <param name="type">種類</param>
    /// <param name="x">キャンバス上の位置</param>
    /// <param name="y">キャンバス上の位置</param>
    /// <returns>MaterialNode*: 足したノード</returns>
    MaterialNode *AddNode(MaterialNodeType type, float x, float y);

    /// <summary>
    /// ノードを消す（つながりも消す。出力ノードは消せない）
    /// </summary>
    /// <param name="nodeId">ノード</param>
    void RemoveNode(int nodeId);

    /// <summary>
    /// つなぐ（入力ピンにつながっていた物は外す）
    /// </summary>
    /// <returns>bool: つないだら true（輪になる・型が合わないなら false）</returns>
    bool Connect(int fromNode, int fromPin, int toNode, int toPin);

    /// <summary>
    /// つながりを外す
    /// </summary>
    /// <param name="linkId">つながり</param>
    void Disconnect(int linkId);

    /// <summary>
    /// 番号でノードを探す
    /// </summary>
    MaterialNode *FindNode(int nodeId);
    const MaterialNode *FindNode(int nodeId) const;

    /// <summary>
    /// 入力ピンにつながっているつながりを探す
    /// </summary>
    const MaterialLink *FindLinkTo(int nodeId, int pin) const;

    /// <summary>
    /// ピクセルシェーダーの HLSL を作る
    /// </summary>
    /// <param name="outSource">HLSL</param>
    /// <param name="outLayout">値とテクスチャの置き場所</param>
    /// <param name="outError">作れなかった理由</param>
    /// <returns>bool: 作れたら true</returns>
    bool GenerateHlsl(std::string &outSource, MaterialGraphLayout &outLayout, std::string &outError) const;

    /// <summary>
    /// 値の置き場所の今の値（定数バッファへ写す）
    /// </summary>
    Vector4 GetSlotValue(const MaterialGraphLayout::ValueSlot &slot) const;

    /// <summary>
    /// JSON にする
    /// </summary>
    json ToJson() const;

    /// <summary>
    /// JSON から戻す
    /// </summary>
    void FromJson(const json &source);

    std::vector<MaterialNode> &GetNodes() { return nodes_; }
    const std::vector<MaterialNode> &GetNodes() const { return nodes_; }
    const std::vector<MaterialLink> &GetLinks() const { return links_; }
    MaterialGraphSettings &GetSettings() { return settings_; }
    const MaterialGraphSettings &GetSettings() const { return settings_; }

  private:
    /// <summary>
    /// from から辿って to に着くか（輪になるかの判定）
    /// </summary>
    bool Reaches(int from, int to) const;

    /// <summary>
    /// ノードの入力ピン数に合わせて値の欄を揃える
    /// </summary>
    static void FitInputs(MaterialNode &node);

    std::vector<MaterialNode> nodes_;     // ノード
    std::vector<MaterialLink> links_;     // つながり
    MaterialGraphSettings settings_;      // 設定
    int nextNodeId_ = 1;                  // 次に振るノード番号
    int nextLinkId_ = 1;                  // 次に振るつながり番号
};

} // namespace Hagine
