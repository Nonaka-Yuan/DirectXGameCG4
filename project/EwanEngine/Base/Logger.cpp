#include "Logger.h"
#include <cassert>
#include <dbghelp.h>
#include <strsafe.h>
#include <filesystem>
#include <fstream>
#include <chrono>

#pragma comment(lib, "Dbghelp.lib")

namespace EwanEngine {
    static std::ofstream logFile;

    void InitializeLogger() {
        // ログのディレクトリに関する操作
        std::filesystem::create_directory("logs"); // logsディレクトリの作成
        // 現在時刻を取得
        std::chrono::system_clock::time_point now = std::chrono::system_clock::now();
        // ログファイルの名前にコンマ何秒はいらないので、削って秒にする
        std::chrono::time_point<std::chrono::system_clock, std::chrono::seconds>
            now_seconds = std::chrono::time_point_cast<std::chrono::seconds>(now);
        // 日本時間に変換
        std::chrono::zoned_time LocalTime{ std::chrono::current_zone(), now_seconds };
        // formatを使って、年月日_時分秒の文字列に変換
        std::string dateString = std::format("{:%Y%m%d_%H%M%S}", LocalTime);
        // 時刻を使ってファイル名を決定
        std::string logFilePath = std::string("logs/") + dateString + ".log";
        // ファイルを作って書き込み準備
        logFile.open(logFilePath);
    }

    void Log(const std::string& message) {
        std::string msgWithNewline = message;
        if (msgWithNewline.back() != '\n') {
            msgWithNewline += '\n';
        }
        OutputDebugStringA(msgWithNewline.c_str());
        if (logFile.is_open()) {
            logFile << msgWithNewline;
            logFile.flush(); // 即座に書き込む
        }
    }

    void Log(std::ostream& os, const std::string& message) {
        os << message << std::endl;
        OutputDebugStringA(message.c_str());
    }

    std::wstring ConvertString(const std::string& str) {
        if (str.empty()) return std::wstring();
        auto sizeNeeded = MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), NULL, 0);
        if (sizeNeeded == 0) return std::wstring();
        std::wstring result(sizeNeeded, 0);
        MultiByteToWideChar(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), &result[0], sizeNeeded);
        return result;
    }

    std::string ConvertString(const std::wstring& str) {
        if (str.empty()) return std::string();
        auto sizeNeeded = WideCharToMultiByte(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), NULL, 0, NULL, NULL);
        if (sizeNeeded == 0) return std::string();
        std::string result(sizeNeeded, 0);
        WideCharToMultiByte(CP_UTF8, 0, str.data(), static_cast<int>(str.size()), result.data(), sizeNeeded, NULL, NULL);
        return result;
    }

    LONG WINAPI ExportDump(EXCEPTION_POINTERS* exception) {
        SYSTEMTIME time;
        GetLocalTime(&time);
        wchar_t filePath[MAX_PATH] = { 0 };
        CreateDirectory(L"./Dumps", nullptr);
        StringCchPrintfW(filePath, MAX_PATH, L"./Dumps/%04d-%02d%02d-%02d%02d.dmp",
            time.wYear, time.wMonth, time.wDay, time.wHour, time.wMinute);

        HANDLE dumpFileHandle = CreateFile(filePath, GENERIC_READ | GENERIC_WRITE,
            FILE_SHARE_WRITE | FILE_SHARE_READ, 0, CREATE_ALWAYS, 0, 0);

        DWORD processId = GetCurrentProcessId();
        DWORD threadId = GetCurrentThreadId();

        MINIDUMP_EXCEPTION_INFORMATION minidumpInformation{ 0 };
        minidumpInformation.ThreadId = threadId;
        minidumpInformation.ExceptionPointers = exception;
        minidumpInformation.ClientPointers = TRUE;

        MiniDumpWriteDump(GetCurrentProcess(), processId, dumpFileHandle, MiniDumpNormal, &minidumpInformation, nullptr, nullptr);

        CloseHandle(dumpFileHandle);
        return EXCEPTION_EXECUTE_HANDLER;
    }
}