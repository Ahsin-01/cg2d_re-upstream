#include "cg/platform/platformTool.hpp"
#include "cg/text/Encoding.hpp"
#include "cg/platform/MainLoop.hpp"
#include <cstdlib>

#include <winsock2.h>
#include <ws2tcpip.h>
#include <Windows.h>
#include <bcrypt.h>
#include <iphlpapi.h>
#include <ipifcons.h>

#include <algorithm>
#include <array>
#include <cstdio> // 原格式化／扫描接口：0x0053B304；直接沿MSVC CRT。
#include <cstring>
#include <new>
#include <format>
#include <limits>
#include <string>
#include <string_view>

#include "cg/core/vm.h"

namespace cg::platform {

// 原函数：0x00534EF0。
std::int32_t GetMacAddress_534EF0(std::wstring& output)
{
    ULONG size = 0;
    const ULONG firstResult =
        ::GetAdaptersAddresses(AF_INET, 0, nullptr, nullptr, &size);
    wchar_t ethernetText[16]{};
    wchar_t wirelessText[16]{};
    if (firstResult != ERROR_BUFFER_OVERFLOW) {
        return -1;
    }

    void* const allocation = std::malloc(static_cast<std::uint32_t>(size));
    auto* const adapters = static_cast<IP_ADAPTER_ADDRESSES*>(allocation);
    const ULONG secondResult =
        ::GetAdaptersAddresses(AF_INET, 0, nullptr, adapters, &size);
    if (secondResult != NO_ERROR) {
        std::free(allocation);
        return -1;
    }

    const IP_ADAPTER_ADDRESSES* selected = adapters;
    ULONG selectedType = 0; // 非空退出循环必经IfType赋值；遍历结束为空时提前返回。
    while (selected != nullptr) {
        if (selected->OperStatus == IfOperStatusUp) {
            // 原534F77每项只取一次类型，资格和格式分支共用此值。
            selectedType = selected->IfType;
            if (selectedType == IF_TYPE_ETHERNET_CSMACD
                || selectedType == IF_TYPE_IEEE80211) {
                break;
            }
        }
        selected = selected->Next;
    }
    if (selected == nullptr) {
        std::free(allocation);
        return -1;
    }

    wchar_t* const text = selectedType == IF_TYPE_ETHERNET_CSMACD
        ? ethernetText : wirelessText;
    // 原两支路均按5→0取六U8；只读volatile视图保留取样序，格式仍按0→5。
    const volatile BYTE* const address = selected->PhysicalAddress;
    const std::uint32_t byte5 = address[5];
    const std::uint32_t byte4 = address[4];
    const std::uint32_t byte3 = address[3];
    const std::uint32_t byte2 = address[2];
    const std::uint32_t byte1 = address[1];
    const std::uint32_t byte0 = address[0];
    std::swprintf(
        text, 16,
        L"%02x%02x%02x%02x%02x%02x",
        byte0, byte1, byte2, byte3, byte4, byte5);

    // 原端两条写出路径均未释放成功获取的适配器缓冲。
    if (std::wcslen(ethernetText) == 12) {
        output = ethernetText;
        return 0;
    }
    if (std::wcslen(wirelessText) == 12) {
        output = wirelessText;
    }
    return 0;
}

// 本端新增：供PrepareServerAddressPolicy使用，原始字节SHA-256转64位小写十六进制；CNG失败返回空串。

// 已移除DNS通道校验（原<服务器域名>.<端口>.re.cg.qoq.im → 8.8.8.8）：
// 该校验只做环境探测，不参与连接参数，且在泛解析下无安全价值，失败时还会静默退出进程。
__declspec(noinline)
void PrepareServerAddressPolicy(std::wstring& serverAddress, std::uint16_t& port)
{
    static_cast<void>(serverAddress);
    static_cast<void>(port);

    VM_HARD_START
#ifdef TAOMOLI
    if (serverAddress == L"taomoli" && port <= 9)
    {
        serverAddress = L"218.78.128.210";
        port = static_cast<std::uint16_t>(9030 + port);
    }
#endif
    VM_HARD_END
}

} // namespace cg::platform
