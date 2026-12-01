#include "cg/platform/ClientEventLog.hpp"

#include <Windows.h>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>

namespace cg::platform {
namespace {

constexpr std::size_t kPathCapacity = 32768;
constexpr std::size_t kAccountCapacity = 96;
constexpr std::size_t kEventLineCapacity = 256;
constexpr std::size_t kEventRingCount = 1024;
constexpr std::size_t kGraphicLineCapacity = 192;
constexpr std::size_t kGraphicRingCount = 4096;
constexpr std::size_t kEventFileLimit = 4U * 1024U * 1024U;
constexpr std::size_t kGraphicFileLimit = 16U * 1024U * 1024U;

struct EventRingSlot {
    char text[kEventLineCapacity];
};

// 环形缓冲只做定长拷贝：异常路径也能安全读取最近若干条。
EventRingSlot gEventRing[kEventRingCount];
volatile LONG gEventWrites = 0;
char gGraphicRing[kGraphicRingCount][kGraphicLineCapacity];
volatile LONG gGraphicWrites = 0;

SRWLOCK gWriteLock = SRWLOCK_INIT;

wchar_t gDirectory[kPathCapacity] {};
bool gDirectoryReady = false;
wchar_t gAccount[kAccountCapacity] {};
wchar_t gEventPath[kPathCapacity] {};
wchar_t gEventOldPath[kPathCapacity] {};
wchar_t gGraphicPath[kPathCapacity] {};
wchar_t gGraphicOldPath[kPathCapacity] {};
std::FILE* gEventFile = nullptr;
std::FILE* gGraphicFile = nullptr;
std::size_t gEventBytes = 0;
std::size_t gGraphicBytes = 0;
std::uint64_t* gGraphicSeen = nullptr;
std::size_t gGraphicSeenWords = 0;

void FormatTimestamp(char* const destination, const std::size_t capacity) noexcept
{
    SYSTEMTIME time {};
    GetLocalTime(&time);
    std::snprintf(destination, capacity, "[%02u:%02u:%02u.%03u] ",
        static_cast<unsigned int>(time.wHour), static_cast<unsigned int>(time.wMinute),
        static_cast<unsigned int>(time.wSecond), static_cast<unsigned int>(time.wMilliseconds));
}

void ComputeDirectory(wchar_t* const destination) noexcept
{
    destination[0] = L'\0';
    const DWORD length = GetModuleFileNameW(nullptr, destination, static_cast<DWORD>(kPathCapacity));
    wchar_t* const separator = length != 0 && length < kPathCapacity
        ? std::wcsrchr(destination, L'\\') : nullptr;
    if (separator != nullptr) {
        separator[1] = L'\0';
    } else {
        destination[0] = L'\0';
    }
}

void PushEventRing(const char* const line) noexcept
{
    const LONG slot = InterlockedIncrement(&gEventWrites) - 1;
    std::snprintf(gEventRing[static_cast<std::size_t>(slot) % kEventRingCount].text,
        kEventLineCapacity, "%s", line);
}

void PushGraphicRing(const char* const line) noexcept
{
    const LONG slot = InterlockedIncrement(&gGraphicWrites) - 1;
    std::snprintf(gGraphicRing[static_cast<std::size_t>(slot) % kGraphicRingCount],
        kGraphicLineCapacity, "%s", line);
}

void DumpEventRing(std::FILE* const file) noexcept
{
    const LONG total = InterlockedCompareExchange(&gEventWrites, 0, 0);
    const LONG start = total > static_cast<LONG>(kEventRingCount)
        ? total - static_cast<LONG>(kEventRingCount) : 0;
    for (LONG slot = start; slot < total; ++slot) {
        const char* const line = gEventRing[static_cast<std::size_t>(slot) % kEventRingCount].text;
        if (line[0] != '\0') {
            static_cast<void>(std::fputs(line, file));
        }
    }
}

void DumpGraphicRing(std::FILE* const file) noexcept
{
    const LONG total = InterlockedCompareExchange(&gGraphicWrites, 0, 0);
    const LONG start = total > static_cast<LONG>(kGraphicRingCount)
        ? total - static_cast<LONG>(kGraphicRingCount) : 0;
    for (LONG slot = start; slot < total; ++slot) {
        const char* const line = gGraphicRing[static_cast<std::size_t>(slot) % kGraphicRingCount];
        if (line[0] != '\0') {
            static_cast<void>(std::fputs(line, file));
        }
    }
}

std::size_t FilePosition(std::FILE* const file) noexcept
{
    const long long position = _ftelli64(file);
    return position > 0 ? static_cast<std::size_t>(position) : 0;
}

void WriteFileLine(std::FILE* const file, const char* const line,
    std::size_t& bytes) noexcept
{
    const std::size_t length = std::strlen(line);
    static_cast<void>(std::fwrite(line, 1, length, file));
    static_cast<void>(std::fflush(file)); // 崩溃时缓冲区内容未必落盘，逐行刷新。
    bytes += length;
}

// 写锁内调用：超过上限时把当前文件改名为*_old并重建空档。
void RotateIfNeeded(const wchar_t* const path, const wchar_t* const oldPath,
    std::FILE*& file, std::size_t& bytes, const std::size_t limit) noexcept
{
    if (file == nullptr || bytes < limit) return;
    static_cast<void>(std::fclose(file));
    file = nullptr;
    static_cast<void>(MoveFileExW(path, oldPath, MOVEFILE_REPLACE_EXISTING));
    file = _wfopen(path, L"wb");
    bytes = 0;
}

// 写锁内调用；返回true表示本局首次见到该图号。
bool MarkGraphicSeen(const std::uint32_t index) noexcept
{
    const std::size_t word = static_cast<std::size_t>(index) / 64U;
    if (word >= gGraphicSeenWords) {
        const std::size_t grownWords = word + 64U;
        auto* const grown = static_cast<std::uint64_t*>(
            std::realloc(gGraphicSeen, grownWords * sizeof(std::uint64_t)));
        if (grown == nullptr) return true; // 记录失败按首见处理，宁可多写不丢条目。
        std::memset(grown + gGraphicSeenWords, 0,
            (grownWords - gGraphicSeenWords) * sizeof(std::uint64_t));
        gGraphicSeen = grown;
        gGraphicSeenWords = grownWords;
    }
    const std::uint64_t mask = 1ULL << (static_cast<std::size_t>(index) % 64U);
    if ((gGraphicSeen[word] & mask) != 0) return false;
    gGraphicSeen[word] |= mask;
    return true;
}

} // namespace

void ResetEventLogForAccount(const wchar_t* const account) noexcept
{
    AcquireSRWLockExclusive(&gWriteLock);
    if (!gDirectoryReady) {
        ComputeDirectory(gDirectory);
        gDirectoryReady = true;
    }

    wchar_t sanitized[kAccountCapacity] {};
    std::size_t length = 0;
    if (account != nullptr) {
        for (const wchar_t* character = account; *character != L'\0'
            && length + 1 < kAccountCapacity; ++character) {
            const wchar_t value = *character;
            const bool invalid = value < 0x20 || value == 0x7F
                || std::wcschr(L"<>:\"/\\|?*", value) != nullptr;
            sanitized[length++] = invalid ? L'_' : value;
        }
    }
    sanitized[length] = L'\0';
    if (length == 0) {
        std::swprintf(sanitized, kAccountCapacity, L"pid%lu",
            static_cast<unsigned long>(GetCurrentProcessId()));
    }

    // 同一账号重复登录（重连）不清空已有记录，保证一次启动一份完整日志。
    if (gEventFile != nullptr && std::wcscmp(gAccount, sanitized) == 0) {
        ReleaseSRWLockExclusive(&gWriteLock);
        return;
    }

    if (gEventFile != nullptr) {
        static_cast<void>(std::fclose(gEventFile));
        gEventFile = nullptr;
    }
    if (gGraphicFile != nullptr) {
        static_cast<void>(std::fclose(gGraphicFile));
        gGraphicFile = nullptr;
    }
    std::wmemcpy(gAccount, sanitized, length + 1);
    gEventBytes = 0;
    gGraphicBytes = 0;

    std::swprintf(gEventPath, kPathCapacity, L"%lscg2d_events_%ls.log", gDirectory, sanitized);
    std::swprintf(gEventOldPath, kPathCapacity, L"%lscg2d_events_%ls_old.log", gDirectory, sanitized);
    std::swprintf(gGraphicPath, kPathCapacity, L"%lscg2d_graphic_%ls.log", gDirectory, sanitized);
    std::swprintf(gGraphicOldPath, kPathCapacity, L"%lscg2d_graphic_%ls_old.log", gDirectory, sanitized);

    gEventFile = _wfopen(gEventPath, L"wb");
    if (gEventFile != nullptr) {
        static_cast<void>(std::fputs(
            "# cg2d event log; ring buffer is dumped to cg2d_events_<account>_<reason>.log on crash\n",
            gEventFile));
        char stamp[24];
        FormatTimestamp(stamp, sizeof(stamp));
        static_cast<void>(std::fprintf(gEventFile, "%s# start pid=%lu account=%ls\n", stamp,
            static_cast<unsigned long>(GetCurrentProcessId()), sanitized));
        static_cast<void>(std::fputs("# ---- buffered before login ----\n", gEventFile));
        DumpEventRing(gEventFile);
        static_cast<void>(std::fputs("# ---- login ----\n", gEventFile));
        static_cast<void>(std::fflush(gEventFile));
        gEventBytes = FilePosition(gEventFile);
    }

    gGraphicFile = _wfopen(gGraphicPath, L"wb");
    if (gGraphicFile != nullptr) {
        static_cast<void>(std::fputs(
            "# cg2d graphic call log; first call of each index plus every [SUSPECT] line\n",
            gGraphicFile));
        DumpGraphicRing(gGraphicFile);
        static_cast<void>(std::fflush(gGraphicFile));
        gGraphicBytes = FilePosition(gGraphicFile);
    }

    ReleaseSRWLockExclusive(&gWriteLock);
}

void LogClientEvent(const char* const format, ...) noexcept
{
    char body[384];
    va_list arguments;
    va_start(arguments, format);
    static_cast<void>(std::vsnprintf(body, sizeof(body), format, arguments));
    va_end(arguments);

    char stamp[24];
    FormatTimestamp(stamp, sizeof(stamp));
    char line[kEventLineCapacity];
    std::snprintf(line, kEventLineCapacity, "%s%s\n", stamp, body);
    PushEventRing(line);

    AcquireSRWLockExclusive(&gWriteLock);
    if (gEventFile != nullptr) {
        RotateIfNeeded(gEventPath, gEventOldPath, gEventFile, gEventBytes, kEventFileLimit);
        if (gEventFile != nullptr) {
            WriteFileLine(gEventFile, line, gEventBytes);
        }
    }
    ReleaseSRWLockExclusive(&gWriteLock);
}

void LogGraphicCall(const std::int32_t index, const std::int32_t fileIndex,
    const std::int32_t sequenceNo, const std::int32_t mapNo,
    const std::uint32_t length, const char* const outcome, const bool suspect) noexcept
{
    char stamp[24];
    FormatTimestamp(stamp, sizeof(stamp));
    char line[kGraphicLineCapacity];
    std::snprintf(line, kGraphicLineCapacity, "%s%sG idx=%d bin=%d seq=%d map=%d len=%u -> %s\n",
        stamp, suspect ? "[SUSPECT]" : "", static_cast<int>(index), static_cast<int>(fileIndex),
        static_cast<int>(sequenceNo), static_cast<int>(mapNo),
        static_cast<unsigned int>(length), outcome != nullptr ? outcome : "?");
    PushGraphicRing(line); // 无论是否落盘，最近4096次调用都留在内存里供崩溃转储。

    bool write = suspect;
    if (!write) {
        AcquireSRWLockExclusive(&gWriteLock);
        write = MarkGraphicSeen(static_cast<std::uint32_t>(index));
        ReleaseSRWLockExclusive(&gWriteLock);
    }
    if (write) {
        AcquireSRWLockExclusive(&gWriteLock);
        if (gGraphicFile != nullptr) {
            RotateIfNeeded(gGraphicPath, gGraphicOldPath, gGraphicFile, gGraphicBytes,
                kGraphicFileLimit);
            if (gGraphicFile != nullptr) {
                WriteFileLine(gGraphicFile, line, gGraphicBytes);
            }
        }
        ReleaseSRWLockExclusive(&gWriteLock);
    }

    if (suspect) {
        LogClientEvent("GRAPHIC idx=%d bin=%d seq=%d map=%d len=%u %s",
            static_cast<int>(index), static_cast<int>(fileIndex), static_cast<int>(sequenceNo),
            static_cast<int>(mapNo), static_cast<unsigned int>(length),
            outcome != nullptr ? outcome : "?");
    }
}

void FlushEventLogRing(const wchar_t* const reason) noexcept
{
    // 异常路径可能正持有写锁，这里只读快照、写新文件，不参与锁竞争。
    wchar_t directory[kPathCapacity];
    ComputeDirectory(directory);

    wchar_t account[kAccountCapacity];
    std::wcsncpy(account, gAccount, kAccountCapacity - 1);
    account[kAccountCapacity - 1] = L'\0';
    if (account[0] == L'\0') {
        std::swprintf(account, kAccountCapacity, L"pid%lu",
            static_cast<unsigned long>(GetCurrentProcessId()));
    }
    const wchar_t* const reasonText = reason != nullptr ? reason : L"unknown";

    wchar_t path[kPathCapacity];
    std::swprintf(path, kPathCapacity, L"%lscg2d_events_%ls_%ls.log", directory, account, reasonText);
    if (std::FILE* const file = _wfopen(path, L"wb")) {
        DumpEventRing(file);
        static_cast<void>(std::fflush(file));
        static_cast<void>(std::fclose(file));
    }

    std::swprintf(path, kPathCapacity, L"%lscg2d_graphic_%ls_%ls.log", directory, account, reasonText);
    if (std::FILE* const file = _wfopen(path, L"wb")) {
        DumpGraphicRing(file);
        static_cast<void>(std::fflush(file));
        static_cast<void>(std::fclose(file));
    }
}

} // namespace cg::platform
