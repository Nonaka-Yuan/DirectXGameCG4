#pragma once
#include <string>
#include <vector>

#include <Windows.h>

namespace EwanEngine {

	void InitializeLogger();
    // ログ出力
    void Log(const std::string& message);

    void Log(std::ostream& os, const std::string& message);

    /// <summary>
    /// 直してほしい問題（シーンが読めない・部品が未登録・GPU の失敗・C# の例外など）。
    /// ログに "[Problem]" を付けて書き、数を数えます。起動テスト（-smoke）はこの数で合否を決めます
    /// </summary>
    void ReportProblem(const std::string& message);
    /// <summary>起動してからの問題（新しい順ではなく起きた順。多すぎる分は捨てる）</summary>
    std::vector<std::string> GetProblems();
    size_t GetProblemCount();

    /// <summary>最近のログの行（外からの操作の窓口が返す用。古い分は捨てる）</summary>
    std::vector<std::string> GetRecentLog(size_t lines);

    // 文字列変換 (string -> wstring)
    std::wstring ConvertString(const std::string& str);
    // 文字列変換 (wstring -> string)
    std::string ConvertString(const std::wstring& str);

    // 例外発生時のダンプ出力用
    LONG WINAPI ExportDump(EXCEPTION_POINTERS* exception);
}