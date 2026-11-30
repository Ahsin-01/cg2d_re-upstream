#pragma once

namespace cg::session {
class ClientSession;
}

namespace cg::world {

// 服务端功能指令，按原始报文行解析（与旧 DLL 的 recv 扫描等价）：
//   fasttrans on/off、fastwar yes/no、nowspeed N / rsspd N（1..5 档）。
void HandleServerTweakLine(const char* line) noexcept;

// 每帧一次（仅当前会话）：战斗转场锁、登出保护、战斗加速帧间隔、定时公告。
void TickClientTweaks(session::ClientSession& session) noexcept;

// 当前是否跳过场景转场（快速切图），已扣除战斗退场与登出保护。
bool FastTransitionActive() noexcept;

// 当前是否免战斗演绎，已扣除登出保护。
bool FastBattleEnabled() noexcept;

} // namespace cg::world
