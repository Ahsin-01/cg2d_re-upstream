#include "cg/world/ClientTweaks.hpp"

#include "ChatHistory.hpp"
#include "cg/audio/LegacyAudio.hpp"
#include "cg/platform/MainLoop.hpp"
#include "cg/session/ClientHost.hpp"
#include "cg/session/ClientSession.hpp"
#include "cg/world/WorldSceneRuntimeState.hpp"

#include <cstdint>
#include <cstring>

namespace cg::world {

namespace {

constexpr std::int32_t kWorldSceneType = 10; // 原常量沿用：10 是战斗场景，普通地图是 9。
constexpr std::int32_t kNormalWorldSceneType = 9;
constexpr std::int32_t kLogoutSceneType = 7;
constexpr std::int32_t kBattleStateLast = 9;
constexpr std::uint64_t kBattleFadeHoldMs = 2000;
constexpr std::uint64_t kBattleSpeedDelayMs = 1000;
constexpr std::uint64_t kAnnounceFirstMs = 60ull * 1000ull;
constexpr std::uint64_t kAnnouncePeriodMs = 30ull * 60ull * 1000ull;
constexpr double kNormalFrameMs = 1000.0 / 60.0;

bool gFastTransition = false; // fasttrans on/off
bool gFastBattle = false;     // fastwar yes/no
std::int32_t gBattleSpeed = 1; // nowspeed/rsspd 1..5

bool gBattleFadeOff = false; // 战斗期间（及结束后 2 秒）保留完整转场
std::uint64_t gBattleFadeEndTick = 0;
bool gLogoutGuard = false;

std::uint64_t gBattleSince = 0;
bool gFrameSpeedApplied = false;

bool gAnnounceArmed = false;
std::uint64_t gAnnounceNextAt = 0;

const char* SkipSpaces(const char* text) noexcept
{
    while (*text == ' ' || *text == '\t') ++text;
    return text;
}

std::int32_t ReadNumber(const char* text) noexcept
{
    std::int32_t value = 0;
    while (*text >= '0' && *text <= '9') {
        value = value * 10 + (*text - '0');
        ++text;
    }
    return value;
}

bool FollowsWith(const char* text, const char* token) noexcept
{
    return std::strncmp(text, token, std::strlen(token)) == 0;
}

void ShowAnnouncement(session::ClientSession& session)
{
    // 归入系统频道（Zd 同类），受聊天栏「系统/综合」过滤。
    AppendChatMessage_44B050(session, L"CN魔力 群85199642 www.cnmlb.com", 4, 3, 2);
    static_cast<void>(audio::PlaySe_52C450(session, 74, 320));
}

} // namespace

void HandleServerTweakLine(const char* line) noexcept
{
    if (line == nullptr || *line == '\0') return;
    if (const char* at = std::strstr(line, "fasttrans")) {
        gFastTransition = !FollowsWith(SkipSpaces(at + 9), "off");
    }
    if (const char* at = std::strstr(line, "fastwar")) {
        const char* value = SkipSpaces(at + 7);
        if (FollowsWith(value, "yes")) {
            gFastBattle = true;
        } else if (FollowsWith(value, "no")) {
            gFastBattle = false;
        }
    }
    const char* speed = std::strstr(line, "nowspeed ");
    if (speed != nullptr) {
        const std::int32_t value = ReadNumber(SkipSpaces(speed + 9));
        if (value >= 1 && value <= 5) gBattleSpeed = value;
    } else if ((speed = std::strstr(line, "rsspd ")) != nullptr) {
        const std::int32_t value = ReadNumber(SkipSpaces(speed + 6));
        if (value >= 1 && value <= 5) gBattleSpeed = value;
    }
}

bool FastTransitionActive() noexcept
{
    return gFastTransition && !gLogoutGuard && !gBattleFadeOff;
}

bool FastBattleEnabled() noexcept
{
    return gFastBattle && !gLogoutGuard;
}

void TickClientTweaks(session::ClientSession& session) noexcept
{
    if (cg::session::GetClientHost().CurrentSession() != &session) return;
    auto& scene = session.WorldScene();
    const std::uint64_t now = platform::ReadTickCount64();

    gLogoutGuard = scene.sceneType == kLogoutSceneType || scene.pendingSceneType == kLogoutSceneType;
    // 战斗态：sceneType 10 且战斗状态机 0..9（200 以上是普通地图流程）。
    const bool battle = scene.sceneType == kWorldSceneType && scene.sceneState >= 0
        && scene.sceneState <= kBattleStateLast;

    if (battle) {
        // 快速切图开启时不锁转场：战斗退场黑幕一并跳过（停在最后一帧）；
        // 关闭时保留完整淡出，用遮罩盖住等服务器回包的间隙。
        gBattleFadeOff = !gFastTransition;
        gBattleFadeEndTick = 0;
        if (gBattleSince == 0) gBattleSince = now;
    } else {
        gBattleSince = 0;
        if (gFastTransition) {
            gBattleFadeOff = false;
            gBattleFadeEndTick = 0;
        } else if (gBattleFadeOff && gBattleFadeEndTick == 0) {
            gBattleFadeEndTick = now;
        } else if (gBattleFadeOff && gBattleFadeEndTick != 0
            && now - gBattleFadeEndTick >= kBattleFadeHoldMs) {
            gBattleFadeOff = false;
            gBattleFadeEndTick = 0;
        }
    }

    if (gLogoutGuard) {
        // 下线时关闭高速战斗，下次上线需重新收到 fastwar yes。
        gFastBattle = false;
        gAnnounceArmed = false;
        gAnnounceNextAt = 0;
    }

    // 战斗加速：刚进战斗先等 1 秒，避免干扰载入；离开战斗还原一次。
    std::int32_t fps = 0;
    if (battle && gBattleSince != 0 && now - gBattleSince >= kBattleSpeedDelayMs) {
        static constexpr std::int32_t kFpsTable[5] = {60, 70, 80, 90, 100};
        fps = kFpsTable[gBattleSpeed - 1];
    }
    if (fps != 0) {
        const double frame = 1000.0 / static_cast<double>(fps);
        platform::gFrameThreshold = frame;
        platform::gFrameIncrement = frame;
        gFrameSpeedApplied = true;
    } else if (gFrameSpeedApplied) {
        platform::gFrameThreshold = kNormalFrameMs;
        platform::gFrameIncrement = kNormalFrameMs;
        gFrameSpeedApplied = false;
    }

    // 定时公告：进入普通地图场景（sceneType 9）1 分钟后首播，之后每 30 分钟一次。
    // 起算后换图、传送、战斗、进出建筑都不打断周期（与旧 DLL 的独立计时线程等价），只在登出时重置。
    if (gLogoutGuard) return;
    if (!gAnnounceArmed) {
        if (scene.sceneType != kNormalWorldSceneType) return;
        gAnnounceArmed = true;
        gAnnounceNextAt = now + kAnnounceFirstMs;
        return;
    }
    if (now < gAnnounceNextAt) return;
    gAnnounceNextAt = now + kAnnouncePeriodMs;
    ShowAnnouncement(session);
}

} // namespace cg::world
