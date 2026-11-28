#include "cg/session/ClientSession.hpp"
#include "cg/network/CgConnection.hpp"
#include "../WindowRuntimeInternal.hpp"
#include "../../world/WorldMapState.hpp"
#include "../../world/WorldUpdateDependencies.hpp"

#include <cstring>
#include <cstdio>
#include <ctime>

namespace cg::ui {

// 固定元素ID；创建与业务查找使用同一枚举，0保留给自动分配。
enum class WindowMiniMailElementId : ElementId {
    ButtonClose = 1,
    HandleInput = 2,
    Send = 3,
    Send_4 = 4,
    Send_5 = 5,
    Send_6 = 6,
    Send_7 = 7,
    Send_8 = 8,
    Send_9 = 9,
    Send_10 = 10,
    Send_11 = 11,
    Send_12 = 12,
    Element13 = 13,
    Element14 = 14,
    Element15 = 15,
    Element16 = 16,
};

namespace detail {

// 控件载荷、窗口状态、组件表与原型。


// 回调与内部函数前置声明。

// 原函数：0x004CB550。
static std::int32_t WindowMiniMail_Update(WindowInstance& callbackWindow, std::int32_t value); // 窗口63首次按目标决定保留输入，再每帧刷新。

// 原函数：0x004CB5D0。
static void WindowMiniMail_Refresh(WindowInstance* callbackWindow); // 同源收件人与八位费用刷新，原混合返回无人消费。

// 原函数：0x004CB6A0。
static std::int32_t WindowMiniMail_Send(WindowInstance& callbackWindow, ElementId elementId, std::int32_t state); // 双层转义发送、插入本地迷你邮件及完整关闭尾。

// 原函数：0x004CB920。
static std::int32_t WindowMiniMail_HandleInput(WindowInstance& callbackWindow, ElementId elementId, std::int32_t state); // 固定元素1输入焦点与非活动绘制。

// 控件载荷、窗口状态、组件表与原型。


static WindowGraphicData gWindowGraphic5799D0 {0x3BA0B, 0, 0, 0, 0, 0xFFFFFFFFu}; // 原全局：0x005799D0。

static WindowGraphicData gWindowGraphic5799E8 {0x3BA06, 0, 0, 0, 0, 0xFFFFFFFFu}; // 原全局：0x005799E8。

static WindowGraphicData gWindowGraphic579A00 {0x3BA07, 0, 0, 0, 0, 0x80FFFFFFu}; // 原全局：0x00579A00。

static WindowGraphicData gWindowGraphic579A78 {0x3BA1B, 0, 0, 0, 0, 0xFFFFFFFFu}; // 原全局：0x00579A78。

static WindowGraphicData gWindowGraphic579AA8 {0x3B539, 0, 0, 0, 0, 0xFFFFFFFFu}; // 原全局：0x00579AA8。

static WindowGraphicData gWindowGraphic579B08 {0x3C123, 0, 0, 0, 0, 0xFFFFFFFFu}; // 原全局：0x00579B08。

static WindowTextPrototype gWindowText579B20 { // 原全局：0x00579B20。
    {0, 12, 0, 0}, L"收件人", // 原常量参考：0x00585CF4。
};

static WindowElementPrototype gWindowElements579B28[16] { // 原全局：0x00579B28。
    {WindowElementType_Graphic, 191, 9, 11, 11, 1, {.graphic = &gWindowGraphic579AA8}, &WindowRuntime_ButtonClose, -1, static_cast<ElementId>(WindowMiniMailElementId::ButtonClose)},
    {WindowElementType_Input, 22, 70, 170, 120, 1, {.unusedValue = 0}, &WindowMiniMail_HandleInput, -1, static_cast<ElementId>(WindowMiniMailElementId::HandleInput)},
    {WindowElementType_Graphic, 154, 28, 50, 18, 1, {.graphic = &gWindowGraphic579A78}, &WindowMiniMail_Send, -1, static_cast<ElementId>(WindowMiniMailElementId::Send)},
    {WindowElementType_Graphic, 80, 30, 0, 0, 1, {.graphic = &gWindowGraphic579B08}, &WindowMiniMail_Send, -1, static_cast<ElementId>(WindowMiniMailElementId::Send_4)},
    {WindowElementType_Graphic, 72, 30, 0, 0, 1, {.graphic = &gWindowGraphic579B08}, &WindowMiniMail_Send, -1, static_cast<ElementId>(WindowMiniMailElementId::Send_5)},
    {WindowElementType_Graphic, 64, 30, 0, 0, 1, {.graphic = &gWindowGraphic579B08}, &WindowMiniMail_Send, -1, static_cast<ElementId>(WindowMiniMailElementId::Send_6)},
    {WindowElementType_Graphic, 56, 30, 0, 0, 1, {.graphic = &gWindowGraphic579B08}, &WindowMiniMail_Send, -1, static_cast<ElementId>(WindowMiniMailElementId::Send_7)},
    {WindowElementType_Graphic, 48, 30, 0, 0, 1, {.graphic = &gWindowGraphic579B08}, &WindowMiniMail_Send, -1, static_cast<ElementId>(WindowMiniMailElementId::Send_8)},
    {WindowElementType_Graphic, 40, 30, 0, 0, 1, {.graphic = &gWindowGraphic579B08}, &WindowMiniMail_Send, -1, static_cast<ElementId>(WindowMiniMailElementId::Send_9)},
    {WindowElementType_Graphic, 32, 30, 0, 0, 1, {.graphic = &gWindowGraphic579B08}, &WindowMiniMail_Send, -1, static_cast<ElementId>(WindowMiniMailElementId::Send_10)},
    {WindowElementType_Graphic, 24, 30, 0, 0, 1, {.graphic = &gWindowGraphic579B08}, &WindowMiniMail_Send, -1, static_cast<ElementId>(WindowMiniMailElementId::Send_11)},
    {WindowElementType_Graphic, 20, 28, 0, 0, 1, {.graphic = &gWindowGraphic579B08}, &WindowMiniMail_Send, -1, static_cast<ElementId>(WindowMiniMailElementId::Send_12)},
    {WindowElementType_Text, 21, 48, 0, 0, 1, {.text = &gWindowText579B20}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowMiniMailElementId::Element13)},
    {WindowElementType_Graphic, 16, 46, 0, 0, 1, {.graphic = &gWindowGraphic5799D0}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowMiniMailElementId::Element14)},
    {WindowElementType_Graphic, 0, 0, 0, 0, 1, {.graphic = &gWindowGraphic5799E8}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowMiniMailElementId::Element15)},
    {WindowElementType_Graphic, 14, 23, 0, 0, 1, {.graphic = &gWindowGraphic579A00}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowMiniMailElementId::Element16)},
};

// 原型：窗口63；原全局：0x0054EE20。
WindowPrototype gWindowPrototypeMiniMail {0, 4, 383, 81, 232, 210, 0x80000080u, 16, gWindowElements579B28, &WindowMiniMail_Update, &WindowRuntime_DrawDefault, &WindowRuntime_ReleaseDefault}; // 63: 54EE20

// 窗口函数实现。

// 原函数：0x004CB5D0。
static void WindowMiniMail_Refresh(WindowInstance* callbackWindow)
{
    WindowInstance* const currentWindow = callbackWindow;
    if (!currentWindow) return;
    auto& inputs = currentWindow->ownerSession->UiFrame().native.inputs;
    if (auto* const element13 = currentWindow->FindElementById(WindowMiniMailElementId::Element13); element13) element13->data.text->text = callbackWindow->ownerSession->UiFrame().native.business.miniMailCompose105F508.name;
    WindowInstance* const window = currentWindow;
    static_cast<void>(WindowInput_ActivateElement(*currentWindow->ownerSession, &inputs.miniMailPrototype, window->x, window->y, 2));
    std::int32_t divisor = 1;
    for (std::int32_t index = 0; index < 8; ++index) {
        const std::int32_t cost = world::detail::ReadCategoryValue105FA20(*callbackWindow->ownerSession);
        auto* const indexedElement = currentWindow->FindElementById(NativeElementKey(index + 3));
        if (indexedElement) {
            indexedElement->data.graphic->imageNo =
                cost < divisor ? 0 : cost / divisor % 10 + 245520;
        }
        divisor *= 10;
    }
    if (world::detail::ReadCategoryValue105FA20(*callbackWindow->ownerSession) == 0) {
        if (auto* const send_4Element = currentWindow->FindElementById(WindowMiniMailElementId::Send_4); send_4Element) send_4Element->data.graphic->imageNo = 245520;
    }
}

// 原函数：0x004CB550。
static std::int32_t WindowMiniMail_Update(WindowInstance& callbackWindow, const std::int32_t value)
{
    auto& inputs = callbackWindow.ownerSession->UiFrame().native.inputs;
    WindowInstance* const currentWindow = &callbackWindow;
    if (!currentWindow) return 0;
    if (value == -1) {
        const std::int32_t mode =
            callbackWindow.ownerSession->UiFrame().native.business.miniMailCompose105F508.target == callbackWindow.ownerSession->WorldScene().mail.data->miniMailSelection ? 1 : 0;
        WindowInstance* const window = currentWindow;
        static_cast<void>(WindowInput_ActivateElement(*callbackWindow.ownerSession, &inputs.miniMailPrototype, window->x, window->y, mode));
        input::SetContext_44B330(*callbackWindow.ownerSession, &inputs.miniMail);
        auto* const handleInputElement = currentWindow->FindElementById(WindowMiniMailElementId::HandleInput);
        if (handleInputElement) {
            callbackWindow.ownerSession->UiFrame().native.pointer.focusedElementData = handleInputElement->data.input;
        }
        auto* const handleInputElement2 = currentWindow->FindElementById(WindowMiniMailElementId::HandleInput);
        if (handleInputElement2) {
            handleInputElement2->data.input->context =
                &inputs.miniMail;
        }
        const std::int32_t target = callbackWindow.ownerSession->UiFrame().native.business.miniMailCompose105F508.target;
        inputs.miniMailPrototype.text.clear();
        callbackWindow.ownerSession->WorldScene().mail.data->miniMailSelection = target;
    }
    WindowMiniMail_Refresh(&callbackWindow);
    return 1;
}

// 原函数：0x004CB920。
static std::int32_t WindowMiniMail_HandleInput(WindowInstance& callbackWindow, const ElementId, const std::int32_t state)
{
    auto& inputs = callbackWindow.ownerSession->UiFrame().native.inputs;
    WindowInstance* const currentWindow = &callbackWindow;
    if (!currentWindow) return 0;
    std::int32_t consumed = 0;
    if ((state & MouseFlag_LDownEvent) != 0) {
        WindowInstance* const window = currentWindow;
        auto* const handleInputElement = window->FindElementById(WindowMiniMailElementId::HandleInput);
        if (handleInputElement) {
            if (callbackWindow.ownerSession->UiFrame().native.pointer.focusedElementData != handleInputElement->data.input) {
                static_cast<void>(WindowInput_ActivateElement(
                    *callbackWindow.ownerSession,
                    &inputs.miniMailPrototype, window->x, window->y, 1));
                input::SetContext_44B330(*callbackWindow.ownerSession, &inputs.miniMail);
                auto* const handleInputElement2 = currentWindow->FindElementById(WindowMiniMailElementId::HandleInput);
                if (handleInputElement2) {
                    callbackWindow.ownerSession->UiFrame().native.pointer.focusedElementData = handleInputElement2->data.input;
                }
                auto* const handleInputElement3 = currentWindow->FindElementById(WindowMiniMailElementId::HandleInput);
                if (handleInputElement3) {
                    handleInputElement3->data.input->context =
                        &inputs.miniMail;
                }
                static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 51, 320));
            }
        }
        consumed = 1;
    }
    if (callbackWindow.ownerSession->UiFrame().inputState.currentContext != &inputs.miniMail) {
        render::DrawInputText_4568A0(*callbackWindow.ownerSession, &inputs.miniMail);
    }
    return consumed;
}

// 原函数：0x004CB6A0。
static std::int32_t WindowMiniMail_Send(WindowInstance& callbackWindow, const ElementId elementId, const std::int32_t state)
{
    auto& npcDialog = callbackWindow.ownerSession->WorldScene().npcDialog;
    auto& uiFrame = callbackWindow.ownerSession->UiFrame();
    auto& inputs = callbackWindow.ownerSession->UiFrame().native.inputs;
    WindowInstance* const currentWindow = &callbackWindow;
    if (!currentWindow) return 0;
    if (elementId != static_cast<ElementId>(WindowMiniMailElementId::Send)) {
        return 0;
    }
    auto* const sendElement = currentWindow->FindElementById(WindowMiniMailElementId::Send);
    if (sendElement) {
        auto* const graphic = sendElement->data.graphic;
        std::int32_t consumed = 0;
        if ((state & MouseFlag_Hover) != 0) {
            graphic->imageNo = 244253;
            std::wstring hint;
            cg::text::FormatTo(hint, kMiniMailCostHint588588, world::detail::ReadCategoryValue105FA20(*callbackWindow.ownerSession));
            uiFrame.hoverText = hint;
            consumed = 1;
        } else {
            graphic->imageNo = 244251;
        }
        if ((state & MouseFlag_LDownEvent) == 0) {
            return consumed;
        }
        if (inputs.miniMail.empty()) {
            static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 55, 320));
            return consumed;
        }
    }
    const std::wstring text = input::ContextText(inputs.miniMail);
    std::wstring storedText; // 内部正文；写文件前仍执行原300字节容量预检。
    {
        char fileBytes[300]{};
        cg::text::StoreGbk(fileBytes, sizeof(fileBytes), text);
        storedText = text;
    }
    const std::wstring escapedName = input::EscapeText(callbackWindow.ownerSession->UiFrame().native.business.miniMailCompose105F508.name, 256);
    const std::wstring escapedText = input::EscapeText(text, 1024);
    const std::wstring combined = std::to_wstring(callbackWindow.ownerSession->UiFrame().native.business.miniMailCompose105F508.target) + L"|" + escapedName + L"|" + escapedText + L"|0";
    const std::wstring packet = input::EscapeTextAndNotify(combined, 1023);
    const std::int32_t target = npcDialog.target;
    const std::int32_t request = npcDialog.request;
    const std::int32_t y = static_cast<std::int32_t>(callbackWindow.ownerSession->WorldScene().map.crypt->playerY);
    const std::int32_t x = static_cast<std::int32_t>(callbackWindow.ownerSession->WorldScene().map.crypt->playerX);
    static_cast<void>(callbackWindow.ownerSession->Connection().SendDialogResponse(x, y, request, target, 8, packet));
    const std::int32_t contact = world::detail::FindMiniMailContactByKey_534370(*callbackWindow.ownerSession, callbackWindow.ownerSession->UiFrame().native.business.miniMailCompose105F508.target);
    if (contact != -1) {
        __time64_t time;
        time = ::_time64(nullptr);
        const std::tm* const calendar = callbackWindow.ownerSession->LocalTime(&time);
        const std::int32_t minute = calendar->tm_min;
        const std::int32_t hour = calendar->tm_hour;
        const std::int32_t day = calendar->tm_mday;
        const std::int32_t month = calendar->tm_mon;
        const std::int32_t year = calendar->tm_year;
        std::wstring timestamp;
        cg::text::FormatTo(timestamp, L"{:4}/{:2}/{:2} {:02}:{:02}",
            year + 1900, month + 1, day, hour, minute);
        world::detail::PrependMiniMailMessage_5343C0(*callbackWindow.ownerSession, contact, 1, timestamp, storedText);
    }
    static_cast<void>(WindowProfileView_RequestCategoryClose(*currentWindow->ownerSession, 3));
    static_cast<void>(WindowProfileView_RequestCategoryClose(*currentWindow->ownerSession, 4));
    static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 78, 320));
    inputs.miniMail.clearText();
    callbackWindow.ownerSession->WorldScene().mail.data->miniMailSelection = -1;
    return 1;
}

} // namespace detail

} // namespace cg::ui
