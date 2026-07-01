#pragma once
#include <string>
#include <Windows.h>

namespace EwanEngine {

	void InitializeLogger();
    // ログ出力
    void Log(const std::string& message);

    void Log(std::ostream& os, const std::string& message);

    // 文字列変換 (string -> wstring)
    std::wstring ConvertString(const std::string& str);
    // 文字列変換 (wstring -> string)
    std::string ConvertString(const std::wstring& str);

    // 例外発生時のダンプ出力用
    LONG WINAPI ExportDump(EXCEPTION_POINTERS* exception);
}