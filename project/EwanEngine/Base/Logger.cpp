#include "Logger.h"
#include <cassert>
#include <dbghelp.h>
#include <strsafe.h>
#include <filesystem>
#include <fstream>
#include <chrono>
#include <deque>
#include <mutex>

#pragma comment(lib, "Dbghelp.lib")

namespace EwanEngine {
    static std::ofstream logFile;

    namespace {
        // 外から読めるように、最近の行と問題を覚えておく（多すぎる分は古い方から捨てる）
        constexpr size_t kRecentLines = 512;
        constexpr size_t kMaxProblems = 256;
        std::mutex g_logMutex;
        std::deque<std::string> g_recent;
        std::vector<std::string> g_problems;
        size_t g_problemCount = 0;
    }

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
        std::lock_guard lock(g_logMutex);
        g_recent.push_back(msgWithNewline.substr(0, msgWithNewline.size() - 1));
        if (g_recent.size() > kRecentLines) { g_recent.pop_front(); }
    }

    void ReportProblem(const std::string& message) {
        Log("[Problem] " + message);
        std::lock_guard lock(g_logMutex);
        ++g_problemCount;
        if (g_problems.size() < kMaxProblems) {
            g_problems.push_back(!message.empty() && message.back() == '\n' ? message.substr(0, message.size() - 1) : message);
        }
    }

    std::vector<std::string> GetProblems() {
        std::lock_guard lock(g_logMutex);
        return g_problems;
    }

    size_t GetProblemCount() {
        std::lock_guard lock(g_logMutex);
        return g_problemCount;
    }

    std::vector<std::string> GetRecentLog(size_t lines) {
        std::lock_guard lock(g_logMutex);
        const size_t n = (std::min)(lines, g_recent.size());
        return std::vector<std::string>(g_recent.end() - static_cast<std::ptrdiff_t>(n), g_recent.end());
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