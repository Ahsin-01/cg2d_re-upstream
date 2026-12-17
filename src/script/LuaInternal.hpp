#pragma once

#include <lua.hpp>
#include <array>
#include <cstdio>
#include <concepts>
#include <exception>
#include <string>
#include <string_view>
#include <vector>
#include "cg/platform/LegacyCryptInt.hpp"
#include "cg/text/Encoding.hpp"

namespace cg::network { class CgConnection; }
namespace cg::session { class ClientSession; }

namespace cg::script {

cg::network::CgConnection& GetLuaConnection(lua_State* state);
lua_State* GetLuaState(session::ClientSession& session);
bool IsLuaShuttingDown(lua_State* state);
void RegisterLuaData(lua_State* state);
void PushPlayer(lua_State* state);
void PushBattleEntry(lua_State* state, int slot);

// 错误日志：Release 也输出到控制台。Lua错误文本本身是GBK字节，按字节原样打印。
inline void LuaLogError(const char* stage, const char* detail) {
    std::printf("[LUA] %s: %s\n", stage ? stage : "error", detail ? detail : "(nil)");
    std::fflush(stdout);
}

// C++文本/分配异常在C API边界转换；离开catch后再触发Lua错误跳转。
template<lua_CFunction Function> int SafeLuaCall(lua_State* L) {
    // lua_close中的脚本终结器不能重新创建已释放的窗口/事件或访问旧句柄。
    try {
        if (IsLuaShuttingDown(L)) return 0;
        return Function(L);
    }
    catch (const std::exception& error) { lua_pushstring(L, error.what()); }
    return lua_error(L);
}

// 统一错误输出：pcall 前挂一层处理，日志里带 文件:行 和 stack traceback。
inline int LuaTracebackHandler(lua_State* L) {
    const char* message = lua_tostring(L, 1);
    if (message == nullptr) {
        if (luaL_callmeta(L, 1, "__tostring") != 0 && lua_type(L, -1) == LUA_TSTRING) {
            message = lua_tostring(L, -1);
        } else {
            message = "(error object is not a string)";
        }
    }
    lua_getglobal(L, "debug");
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "traceback");
        if (lua_isfunction(L, -1)) {
            lua_pushstring(L, message);
            lua_pushinteger(L, 2);
            lua_call(L, 2, 1);
            return 1;
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    lua_pushstring(L, message);
    return 1;
}

// 与 lua_pcall 等价，只是多挂一层带 traceback 的错误处理函数。
inline int LuaProtectedCall(lua_State* L, int nargs, int nresults, int /*errfunc*/ = 0) {
    const int base = lua_gettop(L) - nargs;
    lua_pushcfunction(L, LuaTracebackHandler);
    lua_insert(L, base);
    const int result = lua_pcall(L, nargs, nresults, base);
    lua_remove(L, base);
    return result;
}

// Lua字符串沿既有GBK脚本/协议合同；只在宽文本边界转换。
inline void Push(lua_State* L, std::string_view value) { lua_pushlstring(L, value.data(), value.size()); }
inline void Push(lua_State* L, const std::string& value) { Push(L, std::string_view(value)); }
inline void Push(lua_State* L, const char* value) { lua_pushstring(L, value); }
inline void Push(lua_State* L, std::wstring_view value) { Push(L, text::ToGbk(value)); }
inline void Push(lua_State* L, const std::wstring& value) { Push(L, std::wstring_view(value)); }
inline void Push(lua_State* L, bool value) { lua_pushboolean(L, value); }
inline void Push(lua_State* L, platform::LegacyCryptInt& value) { lua_pushinteger(L, static_cast<std::int32_t>(value)); }
template<std::integral T> void Push(lua_State* L, T value) { lua_pushinteger(L, static_cast<lua_Integer>(value)); }
template<std::floating_point T> void Push(lua_State* L, T value) { lua_pushnumber(L, value); }
template<std::size_t N> void Push(lua_State* L, const std::array<char, N>& value) { lua_pushstring(L, value.data()); }
template<class T, std::size_t N> void Push(lua_State* L, const std::array<T, N>& value) {
    lua_createtable(L, static_cast<int>(N), 0);
    for (std::size_t i = 0; i < N; ++i) { Push(L, value[i]); lua_rawseti(L, -2, static_cast<int>(i + 1)); }
}
template<class T> void Field(lua_State* L, const char* key, T&& value) { Push(L, value); lua_setfield(L, -2, key); }

} // namespace cg::script
