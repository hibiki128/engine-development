#pragma once
#include <functional>
#include <string>
#include <vector>

namespace Hagine {

/// <summary>
/// 確認ダイアログのボタンの見た目
/// </summary>
enum class ConfirmDialogStyle
{
    Confirm, // 確定（保存など）
    Danger,  // 破壊的（巻き戻し・削除など）
    Neutral, // 目立たせない操作
};

/// <summary>
/// 確認ダイアログのボタン1つ
/// </summary>
struct ConfirmDialogButton
{
    std::string label;                                    // ボタンの文字
    std::function<void()> onPress;                        // 押したときの処理
    ConfirmDialogStyle style = ConfirmDialogStyle::Confirm; // 見た目
};

/// <summary>
/// 確認ダイアログの内容
/// </summary>
struct ConfirmDialogDesc
{
    std::string title;                        // 題名
    std::string message;                      // 本文
    std::vector<ConfirmDialogButton> buttons; // ボタン（末尾にキャンセルを自動で追加）
};

/// <summary>
/// 保存・巻き戻しなどの前に出す確認ダイアログ（Enter で先頭のボタン、Esc でキャンセル）
/// </summary>
class ConfirmDialog
{
  public:
    /// <summary>
    /// 内容を指定して開く（開いている物は閉じる）
    /// </summary>
    static void Open(ConfirmDialogDesc desc);

    /// <summary>
    /// 実行とキャンセルの2択で開く
    /// </summary>
    /// <param name="title">題名</param>
    /// <param name="message">本文</param>
    /// <param name="okLabel">実行ボタンの文字</param>
    /// <param name="onOk">実行の処理</param>
    /// <param name="style">実行ボタンの見た目</param>
    static void Ask(const std::string &title, const std::string &message, const std::string &okLabel,
                    std::function<void()> onOk, ConfirmDialogStyle style = ConfirmDialogStyle::Confirm);

    /// <summary>
    /// 保存の確認を開く
    /// </summary>
    /// <param name="target">保存する物の名前（「〇〇を保存しますか？」の〇〇）</param>
    /// <param name="onSave">保存の処理</param>
    static void AskSave(const std::string &target, std::function<void()> onSave);

    /// <summary>
    /// 保存した状態や既定へ戻す確認を開く
    /// </summary>
    /// <param name="message">本文</param>
    /// <param name="okLabel">実行ボタンの文字</param>
    /// <param name="onRevert">戻す処理</param>
    static void AskRevert(const std::string &message, const std::string &okLabel, std::function<void()> onRevert);

    /// <summary>
    /// 開いているダイアログを処理せずに閉じる
    /// </summary>
    static void Close();

    /// <summary>
    /// ダイアログを開いているか
    /// </summary>
    static bool IsOpen();

    /// <summary>
    /// ダイアログを描画（ImGui のフレームの最後に呼ぶ）
    /// </summary>
    static void Draw();
};

} // namespace Hagine
