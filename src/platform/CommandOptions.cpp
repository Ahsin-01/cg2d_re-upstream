#include "cg/network/CgConnection.hpp"
#include "cg/session/ClientSession.hpp"
#include "cg/render/GraphicPendingQueue.hpp"
#include "cg/platform/CommandOptions.hpp"
#include "cg/platform/WindowResolution.hpp"
#include "cg/core/m_log.hpp"

#include "cg/scene/login/LoginScene.hpp"
#include "cg/scene/login/LoginInput.hpp"
#include "cg/scene/login/LoginRequest.hpp"
#include "../scene/login/LoginSavedState.hpp"
#include "cg/resource/ResourceNames.hpp"
#include "cg/resource/ResourcePaths.hpp"
#include "cg/platform/LegacyWindow.hpp"
#include "cg/world/SceneState.hpp"
#include "StartupNative.hpp"

#include "cg/text/Encoding.hpp"
#include <array>
#include <bit>
#include <cstddef>
#include <cstdlib>
#include <cstdio> // 原格式化／扫描接口：0x0053B304、0x0053CADC；直接沿MSVC CRT。
#include <cwchar>
#include <cstring> // 原CRT接口：0x0053BE40、0x0053C2F0；原参数／返回合同由直接调用承接。
#include <string>
#include <string_view>
#include <limits>
#include <filesystem>
#include <iterator>
#include <optional>
#include <utility>

#include "cg/core/vm.h"

namespace cg::platform {

// std::wstring gNewestText = L"/update/newestV2.txt"; // 原全局：0x0058ADA8。
std::wstring gMapPath = L"map"; // 原全局：0x0055DA00。
std::int32_t gDeviceBitsPerPixel = 8; // 原全局：0x00554B70。
std::uint16_t gScanlineSyncMode = 1; // 原全局：0x00554B74。
std::int32_t gNoDelay = 1; // 原全局：0x0055CE68。
std::uint32_t gRendererFlags = 0; // 原全局：0x009A6EC0。
std::int32_t gEnableSound = 1; // 原全局：0x0058D3B8。
std::int32_t gEnableMusic = 1; // 原全局：0x0058D3BC。
std::int32_t gUseStereo = 1; // 原全局：0x0058D3C4。
std::int32_t gEffectVolume = 15; // 原全局：0x0058D3C8。
std::int32_t gMusicVolume = 15; // 原全局：0x0058D3CC。
// 原连续零填充区：前缀、未命名间隔和 W32 运行表不得拆为独立存储。
struct BgmSelectionStorage final {
    std::uint8_t prefix[16]; // 原全局：0x01050840。
    std::uint8_t gap[8]; // 原全局：0x01050850。
    std::uint32_t runtimeWords[200]; // 原全局：0x01050858。
};
static_assert(offsetof(BgmSelectionStorage, runtimeWords) == 0x18);
static_assert(sizeof(BgmSelectionStorage) == 0x338);
static BgmSelectionStorage gBgmSelection1050840 {}; // 原全局：0x01050840。
std::uint8_t (&gBgmFrequencySelectionPrefix)[16] = gBgmSelection1050840.prefix; // 原全局：0x01050840。

std::int8_t ReadBgmFrequencySelectionByte(const std::uint8_t id) noexcept
{
    const auto* bytes =
        reinterpret_cast<const std::uint8_t*>(&gBgmSelection1050840);
    return std::bit_cast<std::int8_t>(bytes[id]);
}

std::int32_t gRendererModeStorage = 0; // 原全局：0x0062A640。
std::uint8_t& gRendererMode = reinterpret_cast<std::uint8_t*>(&gRendererModeStorage)[0]; // 原全局：0x0062A640。

static_assert(sizeof(int) == 4);
static_assert(std::endian::native == std::endian::little);

struct AutoLoginArgument {
    std::uint64_t group;
    std::size_t field; // uu/pw/sv/cv分别对应0/1/2/3。
    std::size_t begin;
    std::size_t end;
    std::wstring_view value; // 借用本次扫描的命令行；消费移动正文后不得继续使用。
};

static std::size_t ArgumentEnd(const std::wstring_view commandLine, std::size_t cursor) noexcept
{
    bool quoted = false;
    while (cursor < commandLine.size()) {
        const wchar_t character = commandLine[cursor];
        if (!quoted && (character == L' ' || character == L'\t')) break;
        if (character == L'"') quoted = !quoted;
        ++cursor;
    }
    return cursor;
}

// NSM01：只识别独立登录参数；其他参数的引号正文不会被扫描成新会话。
static bool NextAutoLoginArgument(
    const std::wstring_view commandLine, std::size_t& cursor, AutoLoginArgument& argument) noexcept
{
    static constexpr std::array<std::wstring_view, 4> keys {L"/uu", L"/pw", L"/sv", L"/cv"};
    while (cursor < commandLine.size()) {
        const auto begin = commandLine.find_first_not_of(L" \t", cursor);
        if (begin == commandLine.npos) break;
        std::size_t field = 0;
        while (field < keys.size() && !commandLine.substr(begin).starts_with(keys[field])) ++field;
        std::size_t position = begin + 3;
        std::uint64_t group = 0;
        bool valid = field < keys.size();
        if (valid) {
            while (position < commandLine.size() && commandLine[position] >= L'0' && commandLine[position] <= L'9') {
                const auto digit = static_cast<std::uint64_t>(commandLine[position] - L'0');
                if (group > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) {
                    valid = false;
                } else if (valid) {
                    group = group * 10 + digit;
                }
                ++position;
            }
            valid = valid && position < commandLine.size() && commandLine[position] == L':';
        }
        if (valid) {
            std::size_t valueBegin = position + 1;
            while (valueBegin < commandLine.size()
                && (commandLine[valueBegin] == L' ' || commandLine[valueBegin] == L'\t')) ++valueBegin;
            if (valueBegin > position + 1 && valueBegin < commandLine.size() && commandLine[valueBegin] == L'/') {
                // 缺值不吞掉下一项，尤其不能将其他编号组作为当前组的正文消费。
                cursor = position + 1;
                argument = {group, field, begin, cursor, {}};
                return true;
            }
            const bool quoted = valueBegin < commandLine.size() && commandLine[valueBegin] == L'"';
            if (quoted) ++valueBegin;
            auto valueEnd = quoted ? commandLine.find(L'"', valueBegin)
                : commandLine.find_first_of(L" \t", valueBegin);
            if (valueEnd == commandLine.npos) valueEnd = commandLine.size();
            cursor = valueEnd + (quoted && valueEnd < commandLine.size() ? 1 : 0);
            argument = {group, field, begin, cursor, commandLine.substr(valueBegin, valueEnd - valueBegin)};
            return true;
        }
        cursor = ArgumentEnd(commandLine, begin);
    }
    cursor = commandLine.size();
    return false;
}

bool FindNextAutoLoginSessionIndex(std::uint64_t& groupIndex) noexcept
{
    bool found = false;
    std::size_t cursor = 0;
    AutoLoginArgument argument {};
    while (NextAutoLoginArgument(gCommandLine, cursor, argument)) {
        if (argument.group != 0 && (!found || argument.group < groupIndex)) {
            groupIndex = argument.group;
            found = true;
        }
    }
    return found;
}

// NSM01：各组独立沿A08发布；处理后即消费，不等待登录结果或向其他会话继承。
__declspec(noinline)
void ConsumeAutoLoginCommandLine(network::CgConnection& connection, const std::uint64_t groupIndex)
{
    std::array<std::wstring, 4> values;
    std::array<bool, 4> present {};
    std::size_t cursor = 0;
    AutoLoginArgument argument {};
    while (NextAutoLoginArgument(gCommandLine, cursor, argument)) {
        if (argument.group == groupIndex && !present[argument.field]) {
            values[argument.field].assign(argument.value);
            present[argument.field] = true;
        }
    }
    const auto& account = values[0];
    const auto& password = values[1];
    const auto& serverText = values[2];
    const auto& characterSlotText = values[3];
    std::int32_t serverIndex = -1;
    auto& request = connection.LoginRequests();
    VM_LIGHT_START

    if (!account.empty() && !password.empty() && !serverText.empty() && !characterSlotText.empty()) {
        wchar_t* endPtr = nullptr;
        long value = std::wcstol(serverText.c_str(), &endPtr, 10);
        serverIndex = (endPtr != nullptr && *endPtr == '\0')
            ? static_cast<std::int32_t>(value) : -1;
        endPtr = nullptr;
        value = std::wcstol(characterSlotText.c_str(), &endPtr, 10);
        request.autoLoginCharacterSlot = (endPtr != nullptr && *endPtr == '\0')
            ? static_cast<std::int32_t>(value) : -1;
        if (request.autoLoginCharacterSlot > 1) {
            request.autoLoginCharacterSlot = -1;
        }
    }

    if (serverIndex >= 0 && !account.empty() && !password.empty()
        && text::ToGbk(account).size() < login::LoginInputValueCapacity
        && text::ToGbk(password).size() < login::LoginInputValueCapacity) {
        login::detail::CacheAutoLoginInputValues(connection.Owner(), account, password);
        connection.Owner().WorldScene().sceneState = 2;
        connection.Owner().WorldScene().sceneType = 2;
        request.password = password;
        request.account = account;
        request.selectedServerIndex = std::bit_cast<std::int16_t>(
            static_cast<std::uint16_t>(serverIndex));
        if (groupIndex != 0) {
            login::SynchronizeLoginServerSelection(connection);
        }
        request.autoLoginPending = true;
    }
    for (auto& value : values) {
        SecureZeroMemory(value.data(), value.size() * sizeof(wchar_t));
    }
    cursor = 0;
    while (NextAutoLoginArgument(gCommandLine, cursor, argument)) {
        if (argument.group != groupIndex) continue;
        const std::size_t removed = argument.end - argument.begin;
        const std::size_t remaining = gCommandLine.size() - removed;
        // 先在原有效区内移动并清尾，再缩短string，避免向size外写入或留下旧密码尾部。
        std::char_traits<wchar_t>::move(gCommandLine.data() + argument.begin,
            gCommandLine.data() + argument.end, gCommandLine.size() - argument.end);
        SecureZeroMemory(gCommandLine.data() + remaining, removed * sizeof(wchar_t));
        gCommandLine.resize(remaining);
        cursor = argument.begin;
    }
    VM_LIGHT_END
}

__declspec(noinline)
bool ConsumeAutoLoginCharacterSlot(network::CgConnection& connection, const std::uint32_t slot) noexcept
{
    VM_LIGHT_START
    bool ret = false;
    auto& request = connection.LoginRequests();
    if (request.autoLoginPending && request.autoLoginCharacterSlot >= 0
        && slot == static_cast<std::uint32_t>(request.autoLoginCharacterSlot))
    {
        request.autoLoginPending = false;
        ret = true;
    }
    VM_LIGHT_END
    return ret;
}

static std::vector<WindowResolution> gResolutions;
static std::size_t gSelectedResolution = 0;
static bool gResolutionRestartPending = false;

static std::optional<std::size_t> ResolutionIndex(const std::wstring_view value) noexcept
{
    if (value.empty()) return std::nullopt;
    std::size_t index = 0;
    for (const wchar_t ch : value) {
        if (ch < L'0' || ch > L'9') return std::nullopt;
        const auto digit = static_cast<std::size_t>(ch - L'0');
        if (index > (std::numeric_limits<std::size_t>::max() - digit) / 10) return std::nullopt;
        index = index * 10 + digit;
    }
    if (index >= gResolutions.size()) return std::nullopt;
    return index;
}

static std::filesystem::path DisplayPreferencesPath()
{
    return std::filesystem::absolute(std::filesystem::path(gDataPath) / L"display.ini");
}

static std::wstring_view UnquoteOption(const std::wstring_view option) noexcept
{
    if (option.size() >= 2 && option.front() == L'"' && option.back() == L'"') {
        return option.substr(1, option.size() - 2);
    }
    return option;
}

static std::size_t StartupResolutionIndex(const std::wstring_view commandLine)
{
    for (std::size_t cursor = 0; cursor < commandLine.size();) {
        const auto begin = commandLine.find_first_not_of(L" \t", cursor);
        if (begin == commandLine.npos) break;
        cursor = ArgumentEnd(commandLine, begin);
        const auto option = UnquoteOption(commandLine.substr(begin, cursor - begin));
        if (!option.starts_with(L"/sz:")) continue;
        if (const auto index = ResolutionIndex(option.substr(4))) return *index;
        m_log_iw(L"/sz 档位无效，沿用已保存的分辨率。\n");
        break;
    }
    try {
        wchar_t saved[32] {};
        const auto count = GetPrivateProfileStringW(L"Display", L"Resolution", L"", saved,
            static_cast<DWORD>(std::size(saved)), DisplayPreferencesPath().c_str());
        if (count < std::size(saved) - 1) return ResolutionIndex(saved).value_or(0);
    } catch (const std::filesystem::filesystem_error&) {
        m_log_iw(L"无法读取分辨率设置，使用第一档。\n");
    }
    return 0;
}

void InitializeWindowResolutions(std::vector<WindowResolution> resolutions)
{
    gResolutions = std::move(resolutions);
    gSelectedResolution = StartupResolutionIndex(gCommandLine);
    const auto& selected = SelectedResolution();
    gWindowWidth = selected.width;
    gWindowHeight = selected.height;
    gGameDpi = static_cast<std::uint32_t>(selected.dpi);
}

const WindowResolution& SelectedResolution() noexcept
{
    return gResolutions[gSelectedResolution];
}

bool SelectAdjacentResolution(const bool previous)
{
    if (previous ? gSelectedResolution == 0 : gSelectedResolution + 1 >= gResolutions.size()) return false;
    const auto next = previous ? gSelectedResolution - 1 : gSelectedResolution + 1;
    try {
        const auto path = DisplayPreferencesPath();
        std::filesystem::create_directories(path.parent_path());
        const auto value = std::to_wstring(next);
        if (WritePrivateProfileStringW(L"Display", L"Resolution", value.c_str(), path.c_str())) {
            gSelectedResolution = next;
            gResolutionRestartPending = true;
            return true;
        }
        m_log_iw(L"分辨率保存失败，错误 %lu。\n", GetLastError());
    } catch (const std::filesystem::filesystem_error& error) {
        m_log_iw(L"分辨率保存失败，错误 %d。\n", error.code().value());
    }
    ShowWideMessage(L"无法保存分辨率，请检查数据目录的写入权限。", L"绘图设定", MB_OK | MB_ICONERROR);
    return false;
}

static std::wstring RestartArguments(const std::wstring_view commandLine)
{
    // 会话创建失败时可能仍有未消费的登录组，连同带空格的值整体跳过。
    std::wstring arguments;
    const auto appendOptions = [&](const std::wstring_view part) {
        for (std::size_t cursor = 0; cursor < part.size();) {
            const auto begin = part.find_first_not_of(L" \t", cursor);
            if (begin == part.npos) break;
            cursor = ArgumentEnd(part, begin);
            const auto option = part.substr(begin, cursor - begin);
            if (UnquoteOption(option).starts_with(L"/sz:")) continue;
            if (!arguments.empty()) arguments.push_back(L' ');
            arguments.append(option);
        }
    };
    std::size_t cursor = 0;
    std::size_t begin = 0;
    AutoLoginArgument login {};
    while (NextAutoLoginArgument(commandLine, cursor, login)) {
        appendOptions(commandLine.substr(begin, login.begin - begin));
        begin = login.end;
    }
    appendOptions(commandLine.substr(begin));
    return arguments;
}

bool ProcessResolutionRestart()
{
    if (!std::exchange(gResolutionRestartPending, false)) return false;
    const auto question = L"已保存分辨率「" + SelectedResolution().name
        + L"」。是否立即重启？\n重启将关闭当前客户端的所有会话，需要重新登录。";
    if (ShowWideMessage(question, L"绘图设定", MB_YESNO | MB_ICONQUESTION | MB_DEFBUTTON2) != IDYES) {
        return false;
    }
    const auto arguments = RestartArguments(gCommandLine);
    if (LaunchReplacementClient(arguments.c_str())) return true;
    ShowWideMessage(L"无法立即重启。已保存的分辨率将在下次启动时生效。", L"绘图设定", MB_OK | MB_ICONERROR);
    return false;
}

// 原 ParseCmdOpt@0x465F00；原参数见 doc/cg2d_command_options.md，A08扩展见ALM01 SPEC。
__declspec(noinline)
int ParseCommandOptions(network::CgConnection& connection)
{
    VM_LIGHT_START
    wchar_t savedata[128] = L"";
    // if (wchar_t* match = const_cast<wchar_t*>(std::wcsstr(gCommandLine.c_str(), L"newest:"))) {
    //     std::swscanf(match + std::wcslen(L"newest:"), L"%127ls", gNewestText);
    // }
    if (wchar_t* match = const_cast<wchar_t*>(std::wcsstr(gCommandLine.c_str(), L"savedata:"))) {
        std::swscanf(match + std::wcslen(L"savedata:"), L"%127ls", savedata);
    }
    if (wchar_t* match = const_cast<wchar_t*>(std::wcsstr(gCommandLine.c_str(), L"datafolder:"))) {
        wchar_t value[128]{}; // 旧命令行解析边界，存储转为宽路径。
        if (std::swscanf(match + std::wcslen(L"datafolder:"), L"%127ls", value) == 1) gDataPath = value;
    }
    if (wchar_t* match = const_cast<wchar_t*>(std::wcsstr(gCommandLine.c_str(), L"binfolder:"))) {
        wchar_t value[128]{};
        if (std::swscanf(match + std::wcslen(L"binfolder:"), L"%127ls", value) == 1) resource::gBinPath = value;
    }
    if (wchar_t* match = const_cast<wchar_t*>(std::wcsstr(gCommandLine.c_str(), L"mapfolder:"))) {
        wchar_t value[128]{}; // 旧命令行解析边界，存储转为宽路径。
        if (std::swscanf(match + std::wcslen(L"mapfolder:"), L"%127ls", value) == 1) gMapPath = value;
    }

    // 原 0x46605C-0x46606B 不使用 savedata 或 gDataPath，固定拼接该路径。
    cg::render::gGraphicQueue.pending.savedPath = L"data\\0\\save.dat";

    HDC deviceContext = GetDC(reinterpret_cast<HWND>(gLegacyWindow));
    gDeviceBitsPerPixel = GetDeviceCaps(deviceContext, BITSPIXEL);
    ReleaseDC(reinterpret_cast<HWND>(gLegacyWindow), deviceContext);

    if (const_cast<wchar_t*>(std::wcsstr(gCommandLine.c_str(), L"nodelay"))) {
        gNoDelay = 0;
    }
    if (wchar_t* match = const_cast<wchar_t*>(std::wcsstr(gCommandLine.c_str(), L"winpos:"))) {
        int x;
        int y;
        std::swscanf(match + std::wcslen(L"winpos:"), L"%d,%d", &x, &y);
        if (x >= 0 && y >= 0) {
            gStartX = x;
            gStartY = y;
        }
    }

    gRendererFlags = 0;
    gRendererMode = 1;
    if (wchar_t* match = const_cast<wchar_t*>(std::wcsstr(gCommandLine.c_str(), L"3Ddevice:"))) {
        std::swscanf(match + std::wcslen(L"3Ddevice:"), L"%d", &gRendererModeStorage);
    }
    if (const_cast<wchar_t*>(std::wcsstr(gCommandLine.c_str(), L"soundoff"))) {
        gEnableSound = 0;
    }
    if (const_cast<wchar_t*>(std::wcsstr(gCommandLine.c_str(), L"musicoff"))) {
        gEnableMusic = 0;
    }
    if (gRequestedRenderMode) {
        gRendererMode = gRequestedRenderMode;
    }
    if (const_cast<wchar_t*>(std::wcsstr(gCommandLine.c_str(), L"onlyactive"))) {
        gRendererFlags |= 0x10;
    }
    connection.Owner().WorldScene().sceneType = 1;
    ConsumeAutoLoginCommandLine(connection, 0);
    // /sz 需等 cgmsv.yml 的 Resolution 列表就绪后再解析。
    VM_LIGHT_END
    return 0;
}

} // namespace cg::platform
