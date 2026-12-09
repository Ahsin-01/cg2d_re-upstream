#pragma once

#include <array>
#include <string>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace cg::session {
class ClientSession;
}
namespace cg::network {
class CgConnection;
}

namespace cg::login {

// 原 0xD69798 的服务器记录；507C80生产，登录查询读取同一地址／端口文本。
struct LoginServerRecord {
    std::wstring address; // +00：最多127字节及NUL。
    std::wstring portText; // +80：最多63字节及NUL，查询时由atoi解析。
    std::uint8_t available; // +C0：地址及端口写完后发布。
};


// 以下存储均被 LoginScene::Process 之外的原函数交叉引用，保持唯一公开定义。
extern std::array<LoginServerRecord, 800> gLoginServerRecords_D69798; // 原 0xD69798，映像零填充。
extern std::array<std::int32_t, 60> gLoginServerGroupCounts_D9F2D4;       // 原 0xD9F2D4，映像零填充。
extern std::wstring gExecutableDigest;       // 原DA3A1C，可执行文件摘要／NLD01第1文本，映像零填充。

// 自动登录按已发布的服务器索引补齐分类、分页、高亮及所属会话按钮图号。
void SynchronizeLoginServerSelection(network::CgConnection& connection);

// 原 LoginScene::Process@0x45FEA0。
std::int32_t ProcessScene_45FEA0(session::ClientSession& session);

// 原 sub_45C2D0@[0x45C2D0,0x45C566)：登录入口外层子状态机。
void ProcessOuterScene_45C2D0(network::CgConnection& connection);

// 原 sub_45C5A0@[0x45C5A0,0x45C7C0)：能力 0/1 的登录场景子状态机。
void ProcessModeScene_45C5A0(network::CgConnection& connection);

} // namespace cg::login
