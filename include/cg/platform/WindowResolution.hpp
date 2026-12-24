#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace cg::platform {

struct WindowResolution {
    std::wstring name;
    int width;
    int height;
    int dpi; // 0 跟随所在显示器。
};

// 所有会话共享同一窗口。启动时在 BinLoader 筛选之前一次性装入列表。
void InitializeWindowResolutions(std::vector<WindowResolution> resolutions);
// 绘图设定只修改下次启动的档位，保持当前游戏尺寸和 DPI。
const WindowResolution& SelectedResolution() noexcept;
bool SelectAdjacentResolution(bool previous);
// 在主循环帧边界询问，只有新进程确认收到启动参数后才退出当前客户端。
bool ProcessResolutionRestart();

} // namespace cg::platform
