#pragma once

namespace cg::platform {

// 主动退出（如图档解码失败）等不走异常过滤器的路径，在结束进程前留现场。
// reason 会作为文件名片段出现在 cg2d_<reason>_*.dmp 中，只用 ASCII。
void WriteClientDumpForReason(const wchar_t* reason) noexcept;

// 主循环（含加载画面）每帧调用一次，供卡死看门狗判断进度。
void ReportClientLoopBeat() noexcept;

} // namespace cg::platform
