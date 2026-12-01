#pragma once

#include <cstdint>

namespace cg::platform {

// 登录发送账号后调用：以账号为文件名在exe目录截断重写本局日志。
// 同进程内同一账号重复调用不重复清空；账号为空时退化为 cg2d_events_pid<pid>.log。
void ResetEventLogForAccount(const wchar_t* account) noexcept;

// 低频事件：写入内存环形缓冲，并立即刷新到文件。
void LogClientEvent(const char* format, ...) noexcept;

// 图档调用：每次调用都进入图档环形缓冲（崩溃时整段转储）。
// 正常调用仅在图号首次出现时落盘；suspect为真时每次都落盘，并追加一条事件日志。
void LogGraphicCall(std::int32_t index, std::int32_t fileIndex, std::int32_t sequenceNo,
    std::int32_t mapNo, std::uint32_t length, const char* outcome, bool suspect) noexcept;

// 崩溃/卡死/主动退出前把环形缓冲转储为
// cg2d_events_<账号>_<reason>.log 与 cg2d_graphic_<账号>_<reason>.log。
void FlushEventLogRing(const wchar_t* reason) noexcept;

} // namespace cg::platform
