#include "cg/session/ClientSession.hpp"
#include "../ui/WindowRuntimeState.hpp"
#include "../platform/imeImpl.hpp"
#include "../platform/WindowProcedureState.hpp"

#include "cg/input/Input.hpp"
#include "cg/render/Font.hpp"
#include "cg/render/TextPendingQueue.hpp"

#include <cstddef>
#include <cstdint>

namespace cg::input {

// 原 CP950 A2 78「│」按用户要求改用单字节 ASCII「|」，绘制按单字节宽度居中。
static inline constexpr wchar_t kCaretText[] = L"|";

// 聊天输入光标按需求整体右移 50px（正文同步右移同一值）。
static inline constexpr std::int32_t kChatCaretOffsetX = 50;

static void DrawBasicCaret(session::ClientSession& session)
{
    auto& inputs = session.UiFrame().native.inputs;
    input::InputContext* const context = session.UiFrame().inputState.currentContext;
    const std::int32_t color = context->color;
    const std::int32_t fontType = render::ResolveFontId(context->fontType);
    const std::int8_t renderMode = static_cast<std::int8_t>(
        static_cast<std::uint8_t>(context->renderMode) + 1U);
    const std::int32_t y = context->y;
    const std::int32_t x = context->x + (context == &inputs.chat ? kChatCaretOffsetX : 0);
    const std::int32_t halfCaretWidth =
        render::GetFontMetrics(fontType).sWidth
        / 2;
    const std::int32_t drawX = x - halfCaretWidth;
    static_cast<void>(render::DrawText2_456670(
        static_cast<std::int16_t>(drawX),
        static_cast<std::int16_t>(y),
        renderMode,
        static_cast<std::int8_t>(fontType),
        static_cast<std::int8_t>(color),
        kCaretText,
        0));
}

static void DrawImeCaret(session::ClientSession& session)
{
    input::InputContext* const preMeasureContext =
        session.UiFrame().inputState.currentContext;
    const std::int32_t color = preMeasureContext->color;
    const std::int32_t fontType = render::ResolveFontId(preMeasureContext->fontType);
    const std::int8_t renderMode = static_cast<std::int8_t>(
        static_cast<std::uint8_t>(preMeasureContext->renderMode) + 1U);
    const std::int32_t y = preMeasureContext->y;
    const std::int32_t cursorPosition =
        session.UiFrame().ime.cursorPosition;

    const std::int32_t measuredWidth = render::Font::measure(
        session.UiFrame().ime.composition,
        fontType,
        cursorPosition);

    input::InputContext* const postMeasureContext =
        session.UiFrame().inputState.currentContext;
    const std::int32_t postMeasureFontType =
        postMeasureContext->fontType;
    const std::int32_t postMeasureX = postMeasureContext->x;
    const std::int32_t halfCaretWidth =
        render::GetFontMetrics(postMeasureFontType).sWidth
        / 2;
    const std::int32_t chatOffset =
        postMeasureContext == &session.UiFrame().native.inputs.chat ? kChatCaretOffsetX : 0;
    const std::int32_t drawX = measuredWidth + (postMeasureX - halfCaretWidth) + chatOffset;
    static_cast<void>(render::DrawText2_456670(
        static_cast<std::int16_t>(drawX),
        static_cast<std::int16_t>(y),
        renderMode,
        static_cast<std::int8_t>(fontType),
        static_cast<std::int8_t>(color),
        kCaretText,
        0));
}

static void AdvanceCaretPhase(session::ClientSession& session)
{
    const std::int32_t nextPhase = session.UiFrame().inputState.caretBlinkPhase + 1;
    const bool resetPhase = nextPhase >= 40;
    session.UiFrame().inputState.caretBlinkPhase = nextPhase;
    if (resetPhase) {
        session.UiFrame().inputState.caretBlinkPhase = 0;
    }
}

// 原 sub_44A410@[0x44A410,0x44A535)。
void DrawAndAdvanceInputCaret_44A410(session::ClientSession& session)
{
    auto& inputs = session.UiFrame().native.inputs;
    input::InputContext* const initialContext = session.UiFrame().inputState.currentContext;
    if (initialContext == nullptr) {
        return;
    }
    if (initialContext == &inputs.chat
        && session.UiFrame().inputState.chatPanelVisible == 0) {
        return;
    }

    if (session.UiFrame().inputState.caretBlinkPhase >= 20) {
        const std::int32_t isIme = platform::IsImeKeyboardLayout_459090();
        if (isIme == 0) {
            DrawBasicCaret(session);
        } else {
            const wchar_t firstCompositionByte =
                session.UiFrame().ime.composition[0];
            if (firstCompositionByte == '\0') {
                DrawBasicCaret(session);
            } else {
                const std::uint8_t firstAttribute =
                    session.UiFrame().ime.attributes.empty() ? 0 : session.UiFrame().ime.attributes[0];
                if (firstAttribute == 0) {
                    DrawImeCaret(session);
                }
            }
        }
    }

    AdvanceCaretPhase(session);
}

} // namespace cg::input
