#include "cg/session/ClientSession.hpp"
#include "cg/network/CgConnection.hpp"
#include "cg/platform/LegacyMouse.hpp"
#include "cg/render/GraphicCacheState.hpp"
#include "cg/render/GraphicPendingQueue.hpp"
#include "cg/render/PngImage.hpp"
#include "cg/render/TextPendingQueue.hpp"
#include "cg/resource/GraphicInfo.hpp"
#include "cg/ui/HitTest.hpp"
#include "cg/world/SceneState.hpp"
#include "cg/Yobi/YobiRuntime.hpp"
#include "../WindowRuntimeInternal.hpp"
#include "../../world/PlayerState.hpp"
#include "../../world/WorldMapState.hpp"
#include "../../world/WorldUpdateDependencies.hpp"

#include <cmath>
#include <cstdlib>
#include <string>
#include <unordered_map>

namespace cg::ui {

// 固定元素ID；创建与业务查找使用同一枚举，0保留给自动分配。
enum class WindowPetAttributesElementId : ElementId {
    EditName = 1,
    ButtonClose = 2,
    SwitchPage = 3,
    Element4 = 4,
    SwitchPage_5 = 5,
    HandleButtons = 6,
    HandleButtons_7 = 7,
    HandleButtons_8 = 8,
    HandleButtons_9 = 9,
    HandleButtons_10 = 10,
    HandleButtons_11 = 11,
    HandleButtons_12 = 12,
    HandleButtons_13 = 13,
    HandleButtons_14 = 14,
    Element15 = 15,
    Element16 = 16,
    Element17 = 17,
    Element18 = 18,
    Element19 = 19,
    Element20 = 20,
    Element21 = 21,
    Element22 = 22,
    Element23 = 23,
    Element24 = 24,
    Element25 = 25,
    Element26 = 26,
    Element27 = 27,
    Element28 = 28,
    Element29 = 29,
    Element30 = 30,
    Element31 = 31,
    Element32 = 32,
    Element33 = 33,
    Element34 = 34,
    Element35 = 35,
    Element36 = 36,
    Element37 = 37,
    Element38 = 38,
    Element39 = 39,
    Element40 = 40,
    Element41 = 41,
    Element42 = 42,
    Element43 = 43,
    Element44 = 44,
    Element45 = 45,
    HandleSideArea = 46,
    SimToggle = 68, // 属性模拟/结束模拟共用按钮。
    SimReset = 69, // 模拟状态重置按钮。
    SimLevelMinus = 70, // 模拟等级降低。
    SimLevelPlus = 71, // 模拟等级提升。
    SimAttrMinus0 = 72, // 体力减点。
    SimAttrMinus1 = 73, // 力量减点。
    SimAttrMinus2 = 74, // 防御减点。
    SimAttrMinus3 = 75, // 敏捷减点。
    SimAttrMinus4 = 76, // 魔法减点。
    SimAddText0 = 77, // 悬停行绿色已分配点数。
    SimAddText1 = 78,
    SimAddText2 = 79,
    SimAddText3 = 80,
    SimAddText4 = 81,
    SimWatermark = 82, // 模拟中水印。
    SimStatus = 83, // 当前处于宠物模拟状态。
    SimConfirm = 84, // 属性模拟确认层。
    SwitchEquipment = 67, // 四个宠物详情页的装备页签统一ID。
};

namespace detail {

// 回调与内部函数前置声明。

// 原函数：0x0048E430。
static std::int32_t WindowPetAttributes_HandleButtons(WindowInstance& callbackWindow, ElementId elementId, std::int32_t state); // 宠物详细属性九按钮，9..13发送加点。

// 原函数：0x0048DAB0。
static std::int32_t WindowPetAttributes_Update(WindowInstance& callbackWindow, std::int32_t value);

// 原函数：0x0048DD00。
static void WindowPetAttributes_Release(WindowInstance&);

// 宠物模拟按钮与确认层回调。
static std::int32_t WindowPetAttributes_HandleSimButton(WindowInstance& callbackWindow, ElementId elementId, std::int32_t state);
static std::int32_t WindowPetAttributes_DrawSimConfirm(WindowInstance& callbackWindow, ElementId elementId, std::int32_t state);

// 宠物模拟状态：服务器 petSIM 数据、模拟等级/加点与计算结果；仅存在于窗口17打开期间。
struct PetSimState {
    bool active = false;
    bool confirmOpen = false;
    bool pending = false;
    std::int32_t pendingSlot = -1;
    std::int32_t slot = -1;
    std::int32_t initLevel = 0;
    std::int32_t maxLevel = 0;
    std::int32_t initBP[5] {}; // 体力/力量/强度(防御)/速度(敏捷)/魔法。
    std::int32_t grade[5] {}; // 体成/力成/强成/敏成/魔成。
    std::int32_t curLevel = 0;
    std::int32_t addBP[5] {};
    double realBP[5] {};
    std::int32_t remainPoints = 0;
    std::int32_t stats[7] {}; // 0 hp, 1 mp, 2 atk, 3 def, 4 agi, 5 mnd, 6 rcv。
    std::int32_t hoverRow = -1;
};

static std::unordered_map<session::ClientSession*, PetSimState> gPetSimStates;

static PetSimState& PetSimStateOf(session::ClientSession* const session)
{
    return gPetSimStates[session];
}

// 成长档位换算：档位个位对应基础成长，满十档额外每档0.420。
static double PetSimGrowth(const std::int32_t grade)
{
    if (grade <= 0) return 0.0;
    static constexpr double baseRow[11] {0.0, 0.040, 0.080, 0.120, 0.160, 0.205, 0.250, 0.290, 0.330, 0.370, 0.415};
    std::int32_t r = grade % 10;
    if (r == 0) r = 10;
    const std::int32_t k = (grade - r) / 10;
    return baseRow[r] + static_cast<double>(k) * 0.420;
}

// 按参考模拟算法重算基础BP、七维能力与剩余点数。
static void PetSimRecalc(PetSimState& sim)
{
    const std::int32_t deltaL = sim.curLevel > sim.initLevel ? sim.curLevel - sim.initLevel : 0;
    // 服务端 petSIM 的 BP 为游戏内部放大100倍值（如 4085=40.85），按 pet_sim.lua 先除以100再加成长。
    for (std::int32_t i = 0; i < 5; ++i) {
        sim.realBP[i] = static_cast<double>(sim.initBP[i]) / 100.0 + static_cast<double>(deltaL) * PetSimGrowth(sim.grade[i]);
    }
    const double tv = sim.realBP[0] + sim.addBP[0];
    const double ts = sim.realBP[1] + sim.addBP[1];
    const double tt = sim.realBP[2] + sim.addBP[2];
    const double td = sim.realBP[3] + sim.addBP[3];
    const double tm = sim.realBP[4] + sim.addBP[4];
    sim.stats[0] = static_cast<std::int32_t>(std::floor(20.0 + tv * 8.0 + ts * 2.0 + tt * 3.0 + td * 3.0 + tm * 1.0));
    sim.stats[1] = static_cast<std::int32_t>(std::floor(20.0 + tv * 1.0 + ts * 2.0 + tt * 2.0 + td * 2.0 + tm * 10.0));
    sim.stats[2] = static_cast<std::int32_t>(std::floor(20.0 + tv * 0.2 + ts * 2.7 + tt * 0.3 + td * 0.3 + tm * 0.2));
    sim.stats[3] = static_cast<std::int32_t>(std::floor(20.0 + tv * 0.2 + ts * 0.3 + tt * 3.0 + td * 0.3 + tm * 0.2));
    sim.stats[4] = static_cast<std::int32_t>(std::floor(20.0 + tv * 0.1 + ts * 0.2 + tt * 0.2 + td * 2.0 + tm * 0.1));
    sim.stats[5] = static_cast<std::int32_t>(std::floor(100.0 - tv * 0.3 - ts * 0.1 + tt * 0.2 - td * 0.1 + tm * 0.8));
    sim.stats[6] = static_cast<std::int32_t>(std::floor(100.0 + tv * 0.8 - ts * 0.1 - tt * 0.1 + td * 0.2 - tm * 0.3));
    std::int32_t used = 0;
    for (std::int32_t i = 0; i < 5; ++i) used += sim.addBP[i];
    const std::int32_t allowed = sim.curLevel > sim.initLevel ? sim.curLevel - sim.initLevel : 0;
    sim.remainPoints = allowed - used;
}

// 控件载荷、窗口状态、组件表与原型。

static WindowGraphicData gWindowGraphic565680 {0x3BAF0, 0, 0, 0, 0, 0xFFFFFFFFu}; // 原全局：0x00565680。

static WindowGraphicData gWindowGraphic5658D8 {0x3B53B, 0, 0, 0, 0, 0xFFFFFFFFu}; // 原全局：0x005658D8。

// 宠物模拟新增图档：640141/640142/640143 属性模拟悬停/普通/按下，640138/640139/640140 结束模拟悬停/普通/按下，640145/640146/640147 重置悬停/普通/按下，640144 模拟水印。
static WindowGraphicData gWindowGraphicSimToggle {640142, 0, 0, 0, 0, 0xFFFFFFFFu, 640141, 640143, 640142};
static WindowGraphicData gWindowGraphicSimReset {640146, 0, 0, 0, 0, 0xFFFFFFFFu, 640145, 640147, 640146};
static WindowGraphicData gWindowGraphicSimMinus {0x3B53E, 0, 0, 0, 0, 0xFFFFFFFFu, 0x3B540, 0x3B53F, 0x3B53E};
static WindowGraphicData gWindowGraphicSimPlus {0x3B53B, 0, 0, 0, 0, 0xFFFFFFFFu, 0x3B53D, 0x3B53C, 0x3B53B};
static WindowGraphicData gWindowGraphicSimWatermark {640144, 0, 0, 0, 0, 0xFFFFFFFFu};
static WindowTextPrototype gWindowTextSimGreen {{5, 12, 0, 0}, L"+0"};
static WindowTextPrototype gWindowTextSimStatus {{4, 12, 0, 0}, L"当前处于宠物模拟状态"};

static WindowElementPrototype gWindowElements566200[64] { // 原全局：0x00566200。
    // 宠物模拟新增元素：seqNo 小者在窗口同层上层，放最前避免被原内容框和背景遮挡；水印 640144 插在文本与背景之间（文本/按钮之下、背景之上）。
    {WindowElementType_EventArea, 18, 89, 204, 150, 0, {.unusedValue = 0}, &WindowPetAttributes_DrawSimConfirm, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimConfirm)},
    {WindowElementType_Graphic, 111, 253, 52, 17, 0, {.graphic = &gWindowGraphicSimToggle}, &WindowPetAttributes_HandleSimButton, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimToggle)},
    {WindowElementType_Graphic, 168, 46, 36, 13, 0, {.graphic = &gWindowGraphicSimReset}, &WindowPetAttributes_HandleSimButton, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimReset)},
    {WindowElementType_Graphic, 121, 47, 12, 11, 0, {.graphic = &gWindowGraphicSimMinus}, &WindowPetAttributes_HandleSimButton, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimLevelMinus)},
    {WindowElementType_Graphic, 136, 47, 12, 11, 0, {.graphic = &gWindowGraphicSimPlus}, &WindowPetAttributes_HandleSimButton, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimLevelPlus)},
    {WindowElementType_Graphic, 63, 113, 12, 11, 0, {.graphic = &gWindowGraphicSimMinus}, &WindowPetAttributes_HandleSimButton, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimAttrMinus0)},
    {WindowElementType_Graphic, 63, 128, 12, 11, 0, {.graphic = &gWindowGraphicSimMinus}, &WindowPetAttributes_HandleSimButton, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimAttrMinus1)},
    {WindowElementType_Graphic, 63, 143, 12, 11, 0, {.graphic = &gWindowGraphicSimMinus}, &WindowPetAttributes_HandleSimButton, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimAttrMinus2)},
    {WindowElementType_Graphic, 63, 158, 12, 11, 0, {.graphic = &gWindowGraphicSimMinus}, &WindowPetAttributes_HandleSimButton, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimAttrMinus3)},
    {WindowElementType_Graphic, 63, 173, 12, 11, 0, {.graphic = &gWindowGraphicSimMinus}, &WindowPetAttributes_HandleSimButton, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimAttrMinus4)},
    {WindowElementType_Text, 90, 114, 0, 0, 0, {.text = &gWindowTextSimGreen}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimAddText0)},
    {WindowElementType_Text, 90, 129, 0, 0, 0, {.text = &gWindowTextSimGreen}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimAddText1)},
    {WindowElementType_Text, 90, 144, 0, 0, 0, {.text = &gWindowTextSimGreen}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimAddText2)},
    {WindowElementType_Text, 90, 159, 0, 0, 0, {.text = &gWindowTextSimGreen}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimAddText3)},
    {WindowElementType_Text, 90, 174, 0, 0, 0, {.text = &gWindowTextSimGreen}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimAddText4)},
    {WindowElementType_Text, 62, 239, 0, 0, 0, {.text = &gWindowTextSimStatus}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimStatus)},
    // 原窗口17元素（保持原有相对顺序）。
    {WindowElementType_Graphic, 186, 275, 35, 25, 1, {.graphic = &gPetEquipmentPageGraphic}, &WindowPetDetail_SwitchPage, -1, static_cast<ElementId>(WindowPetAttributesElementId::SwitchEquipment)},
    {WindowElementType_Input, 66, 31, 96, 12, 1, {.unusedValue = 0}, &WindowPetDetail_EditName, -1, static_cast<ElementId>(WindowPetAttributesElementId::EditName)},
    {WindowElementType_Graphic, 225, 9, 12, 12, 1, {.graphic = &gWindowGraphic565638}, &WindowRuntime_ButtonClose, -1, static_cast<ElementId>(WindowPetAttributesElementId::ButtonClose)},
    {WindowElementType_Graphic, 27, 275, 35, 25, 1, {.graphic = &gWindowGraphic5656B0}, &WindowPetDetail_SwitchPage, -1, static_cast<ElementId>(WindowPetAttributesElementId::SwitchPage)},
    {WindowElementType_Graphic, 80, 275, 35, 25, 1, {.graphic = &gWindowGraphic5656C8}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element4)},
    {WindowElementType_Graphic, 133, 275, 35, 25, 1, {.graphic = &gWindowGraphic5656E0}, &WindowPetDetail_SwitchPage, -1, static_cast<ElementId>(WindowPetAttributesElementId::SwitchPage_5)},
    {WindowElementType_Graphic, 187, 28, 32, 16, 1, {.graphic = &gWindowGraphic565650}, &WindowPetAttributes_HandleButtons, -1, static_cast<ElementId>(WindowPetAttributesElementId::HandleButtons)},
    {WindowElementType_Graphic, 175, 253, 49, 15, 1, {.graphic = &gWindowGraphic5658C0}, &WindowPetAttributes_HandleButtons, -1, static_cast<ElementId>(WindowPetAttributesElementId::HandleButtons_7)},
    {WindowElementType_Graphic, 21, 253, 13, 15, 1, {.graphic = &gWindowGraphic565878}, &WindowPetAttributes_HandleButtons, -1, static_cast<ElementId>(WindowPetAttributesElementId::HandleButtons_8)},
    {WindowElementType_Graphic, 65, 253, 13, 15, 1, {.graphic = &gWindowGraphic565890}, &WindowPetAttributes_HandleButtons, -1, static_cast<ElementId>(WindowPetAttributesElementId::HandleButtons_9)},
    {WindowElementType_Graphic, 76, 113, 10, 10, 1, {.graphic = &gWindowGraphic5658D8}, &WindowPetAttributes_HandleButtons, -1, static_cast<ElementId>(WindowPetAttributesElementId::HandleButtons_10)},
    {WindowElementType_Graphic, 76, 128, 10, 10, 1, {.graphic = &gWindowGraphic5658D8}, &WindowPetAttributes_HandleButtons, -1, static_cast<ElementId>(WindowPetAttributesElementId::HandleButtons_11)},
    {WindowElementType_Graphic, 76, 143, 10, 10, 1, {.graphic = &gWindowGraphic5658D8}, &WindowPetAttributes_HandleButtons, -1, static_cast<ElementId>(WindowPetAttributesElementId::HandleButtons_12)},
    {WindowElementType_Graphic, 76, 158, 10, 10, 1, {.graphic = &gWindowGraphic5658D8}, &WindowPetAttributes_HandleButtons, -1, static_cast<ElementId>(WindowPetAttributesElementId::HandleButtons_13)},
    {WindowElementType_Graphic, 76, 173, 10, 10, 1, {.graphic = &gWindowGraphic5658D8}, &WindowPetAttributes_HandleButtons, -1, static_cast<ElementId>(WindowPetAttributesElementId::HandleButtons_14)},
    {WindowElementType_Text, 66, 31, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element15)},
    {WindowElementType_Text, 63, 48, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element16)},
    {WindowElementType_Text, 55, 65, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element17)},
    {WindowElementType_Text, 140, 65, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element18)},
    {WindowElementType_Text, 44, 256, 0, 0, 1, {.text = &gWindowText565988}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element19)},
    {WindowElementType_Text, 93, 98, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element20)},
    {WindowElementType_Text, 93, 114, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element21)},
    {WindowElementType_Text, 93, 129, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element22)},
    {WindowElementType_Text, 93, 144, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element23)},
    {WindowElementType_Text, 93, 159, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element24)},
    {WindowElementType_Text, 93, 174, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element25)},
    {WindowElementType_Text, 93, 197, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element26)},
    {WindowElementType_Text, 93, 212, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element27)},
    {WindowElementType_Text, 155, 97, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element28)},
    {WindowElementType_Text, 205, 98, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element29)},
    {WindowElementType_Text, 155, 114, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element30)},
    {WindowElementType_Text, 205, 113, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element31)},
    {WindowElementType_Text, 155, 144, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element32)},
    {WindowElementType_Text, 205, 144, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element33)},
    {WindowElementType_Text, 155, 159, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element34)},
    {WindowElementType_Text, 205, 159, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element35)},
    {WindowElementType_Text, 155, 174, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element36)},
    {WindowElementType_Text, 205, 174, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element37)},
    {WindowElementType_Text, 155, 197, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element38)},
    {WindowElementType_Text, 205, 197, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element39)},
    {WindowElementType_Text, 155, 212, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element40)},
    {WindowElementType_Text, 205, 212, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element41)},
    {WindowElementType_Text, 155, 227, 0, 0, 1, {.text = &gWindowText565950}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element42)},
    {WindowElementType_Graphic, 18, 32, 0, 0, 1, {.graphic = &gWindowGraphic565680}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element43)},
    {WindowElementType_Graphic, 13, 26, 0, 0, 0, {.graphic = &gWindowGraphicSimWatermark}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::SimWatermark)},
    {WindowElementType_Graphic, 0, 0, 0, 0, 1, {.graphic = &gWindowGraphic565608}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element44)},
    {WindowElementType_Graphic, 14, 25, 0, 0, 1, {.graphic = &gWindowGraphic565620}, &WindowElement_NoOp, -1, static_cast<ElementId>(WindowPetAttributesElementId::Element45)},
    {WindowElementType_EventArea, 250, 0, 20, 130, 1, {.unusedValue = 0}, &WindowElement_HandleSideArea, -1, static_cast<ElementId>(WindowPetAttributesElementId::HandleSideArea)},
};

// 原型：窗口17；原全局：0x0054E5A0。
WindowPrototype gWindowPrototypePetAttributes {0, 4, 365, 83, 245, 306, 0x80010101u, 64, gWindowElements566200, &WindowPetAttributes_Update, &WindowRuntime_DrawDefault, &WindowPetAttributes_Release}; // 17: 54E5A0

// 窗口函数实现。

// 按钮显隐和长按期间的每次请求共用同一单项上限。
static std::int32_t WindowPetAttributes_AllocationLimit(const world::PetRuntimeRecord& pet)
{
    std::int32_t total = 0;
    for (std::int32_t attribute = 0; attribute < 5; ++attribute) {
        total += pet.values70[attribute];
    }
    total += pet.lvFlag6C;
    return total / 2;
}

// 窗口17完整属性刷新；显示逐项取号，加点判断单独固定宠物，见window_17.md。
// 原函数：0x00490780。
static void WindowPetAttributes_Refresh(WindowInstance* callbackWindow)
{
    WindowInstance* const currentWindow = callbackWindow;
    if (!currentWindow) return;
    auto& session = *callbackWindow->ownerSession;
    auto& business = callbackWindow->ownerSession->UiFrame().native.business;
    auto& inputs = currentWindow->ownerSession->UiFrame().native.inputs;
    auto& sim = PetSimStateOf(callbackWindow->ownerSession);
    const auto selectedPet = [&business, callbackWindow]() -> world::PetRuntimeRecord& {
        const auto index = std::bit_cast<std::int16_t>(
            callbackWindow->ownerSession->WorldScene().petPairs[business.selectedPetCC3E5C].index);
        return (*callbackWindow->ownerSession->WorldScene().petRecords)[index];
    };
    // 空宠物、切换宠物或等待回包期间切换槽位时退出模拟/关闭确认层。
    if (selectedPet().used == 0
        || (sim.active && sim.slot != business.selectedPetCC3E5C)
        || (sim.confirmOpen && sim.slot != business.selectedPetCC3E5C)
        || (sim.pending && sim.pendingSlot != business.selectedPetCC3E5C)) {
        sim = PetSimState{};
    }
    // 模拟中悬停基本值行：显示减点按钮与绿色已分配点数。
    if (sim.active) {
        std::int32_t hoverRow = -1;
        for (std::int32_t row = 0; row < 5; ++row) {
            const std::int32_t rowY = 113 + row * 15;
            if (HitTestMouseRect_5049A0(session, currentWindow->x + 44, currentWindow->y + rowY - 1,
                    currentWindow->x + 130, currentWindow->y + rowY + 12, -1) != 0) {
                hoverRow = row;
                break;
            }
        }
        sim.hoverRow = hoverRow;
    } else {
        sim.hoverRow = -1;
    }
    const bool simActive = sim.active;
    bool simChanged = false;
    if (simActive) {
        simChanged = sim.curLevel != sim.initLevel;
        for (std::int32_t attribute = 0; attribute < 5; ++attribute) {
            if (sim.addBP[attribute] != 0) simChanged = true;
        }
    }
    const auto copyTextAfterScan = [currentWindow](const std::int32_t element, const std::wstring_view text) {
        auto* elementsWindow = currentWindow;
        auto* const dataElement = elementsWindow->FindElementById(NativeElementKey(element));
        if (dataElement) {
            auto* const data = dataElement->data.text;
            data->text = text;
        }
        return;
    };
    const auto copyTextBeforeScan = [currentWindow](const std::int32_t element, const std::wstring_view text) {
        auto* const dataElement = currentWindow->FindElementById(NativeElementKey(element));
        if (dataElement) {
            auto* const data = dataElement->data.text;
            data->text = text;
        }
    };
    constexpr std::int32_t valueElements[] {
        14, 15, 16, 17, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28,
        29, 30, 31, 32, 33, 34, 35, 36, 37, 38, 39, 40, 41,
    };
    std::wstring buffer;
    const auto writeNumber = [&](const std::int32_t element, const std::int32_t value) {
        buffer = std::format(L"{:>3}", value);
        copyTextBeforeScan(element, buffer);
    };
    if (selectedPet().used != 0) {
        for (const std::int32_t element : valueElements) {
            if (auto* const indexedElement = currentWindow->FindElementById(NativeElementKey(element)); indexedElement) indexedElement->visible = 1;
        }
        const bool customName = selectedPet().name6BD[0] != '\0';
        input::InputContext* const activeInput = currentWindow->ownerSession->UiFrame().inputState.currentContext;
        // 原名分支在输入身份判断前固定elements，自定义名分支在判断后读取。
        auto* originalNameElement = customName ? nullptr : currentWindow->FindElementById(WindowPetAttributesElementId::Element15);
        if (activeInput == &inputs.petName) {
            if (customName) {
                if (auto* const element15 = currentWindow->FindElementById(WindowPetAttributesElementId::Element15); element15) element15->visible = 0;
            } else {
                if (originalNameElement) originalNameElement->visible = 0;
            }
            const std::wstring text = input::ContextText(*inputs.petNamePrototype.input.context);
            WindowInstance* const window = currentWindow;
            business.petNameDraftD45E74 = text;
            const std::int32_t y = window->y;
            const std::int32_t x = window->x;
            static_cast<void>(WindowInput_ActivateElement(*currentWindow->ownerSession, &inputs.petNamePrototype, x, y, 1));
        } else {
            if (customName) {
                if (auto* const element15 = currentWindow->FindElementById(WindowPetAttributesElementId::Element15); element15) element15->visible = 1;
                copyTextBeforeScan(14, business.petNameDraftD45E74);
            } else {
                if (originalNameElement) originalNameElement->visible = 1;
                copyTextAfterScan(14, business.petNameDraftD45E74);
            }
            const auto& compared = selectedPet();
            const wchar_t* const name = customName ? compared.name6BD.data() : compared.name6AC.data();
            const bool changed = business.petNameDraftD45E74.compare(name) != 0;
            auto* const element15 = currentWindow->FindElementById(WindowPetAttributesElementId::Element15);
            if (element15) {
                auto* const data = element15->data.text;
                data->style.color = changed ? 6 : 0;
            }
        }
        const auto& compared = selectedPet();
        const wchar_t* const name = customName ? compared.name6BD.data() : compared.name6AC.data();
        const bool changed = business.petNameDraftD45E74.compare(name) != 0;
        if (auto* const handleButtonsElement = currentWindow->FindElementById(WindowPetAttributesElementId::HandleButtons); handleButtonsElement) handleButtonsElement->visible = changed ? 1 : 0;

        writeNumber(15, simActive ? sim.curLevel : selectedPet().value08);
        const std::int32_t maxHp = static_cast<std::int32_t>(selectedPet().values0C[1]);
        const std::int32_t hp = static_cast<std::int32_t>(selectedPet().values0C[0]);
        if (simActive && simChanged) {
            buffer = std::format(L"{:>4}/{:>4}", sim.stats[0], sim.stats[0]);
        } else {
            buffer = std::format(L"{:>4}/{:>4}", hp, maxHp);
        }
        copyTextAfterScan(16, buffer);
        const std::int32_t maxFp = static_cast<std::int32_t>(selectedPet().values0C[3]);
        const std::int32_t fp = static_cast<std::int32_t>(selectedPet().values0C[2]);
        if (simActive && simChanged) {
            buffer = std::format(L"{:>4}/{:>4}", sim.stats[1], sim.stats[1]);
        } else {
            buffer = std::format(L"{:>4}/{:>4}", fp, maxFp);
        }
        copyTextAfterScan(17, buffer);
        writeNumber(19, simActive ? sim.remainPoints : selectedPet().lvFlag6C);
        for (std::int32_t attribute = 0; attribute < 5; ++attribute) {
            std::int32_t value = selectedPet().values70[attribute];
            if (simActive && simChanged) {
                value = static_cast<std::int32_t>(std::floor(sim.realBP[attribute] + sim.addBP[attribute]));
            }
            writeNumber(20 + attribute, value);
        }
        writeNumber(25, selectedPet().values70[10]);
        writeNumber(26, selectedPet().value6A4);
        constexpr std::int32_t valueIndexes[] {17, 19, 18, 20, 11, 14, 12, 15, 13, 16, 5, 8, 6, 9, 7};
        constexpr std::int32_t simStatIndex[] {2, 5, 3, 6, 4}; // 攻击/精神/防御/回复/敏捷。
        for (std::int32_t index = 0; index < 15; ++index) {
            std::int32_t value = selectedPet().values70[valueIndexes[index]];
            if (simActive && simChanged && index >= 10) {
                value = sim.stats[simStatIndex[index - 10]];
            }
            writeNumber(27 + index, value);
        }

        for (std::int32_t element = 9; element <= 13; ++element) {
            if (auto* const indexedElement = currentWindow->FindElementById(NativeElementKey(element)); indexedElement) indexedElement->visible = 0;
        }
        const auto& allocationPet = selectedPet();
        if (simActive) {
            // 模拟中等级提升过（有可分配点数）才显示5行加点按钮。
            if (sim.curLevel > sim.initLevel) {
                for (std::int32_t attribute = 0; attribute < 5; ++attribute) {
                    if (auto* const indexedElement = currentWindow->FindElementById(NativeElementKey(9 + attribute)); indexedElement) indexedElement->visible = 1;
                }
            }
        } else if (allocationPet.lvFlag6C > 0) {
            const std::int32_t threshold = WindowPetAttributes_AllocationLimit(allocationPet);
            for (std::int32_t attribute = 0; attribute < 5; ++attribute) {
                if (allocationPet.values70[attribute] < threshold) {
                    if (auto* const indexedElement = currentWindow->FindElementById(NativeElementKey(9 + attribute)); indexedElement) indexedElement->visible = 1;
                }
            }
        }
    } else {
        for (const std::int32_t element : valueElements) {
            if (auto* const indexedElement = currentWindow->FindElementById(NativeElementKey(element)); indexedElement) indexedElement->visible = 0;
        }
        for (std::int32_t element = 9; element <= 13; ++element) {
            if (auto* const indexedElement = currentWindow->FindElementById(NativeElementKey(element)); indexedElement) indexedElement->visible = 0;
        }
    }
    buffer = std::format(L"{}/{}", business.selectedPetCC3E5C + 1, 5);
    copyTextBeforeScan(18, buffer);

    const bool petUsed = selectedPet().used != 0;
    const bool simOn = simActive && petUsed;
    const auto setVisible = [currentWindow](const WindowPetAttributesElementId id, const bool visible) {
        if (auto* const element = currentWindow->FindElementById(static_cast<ElementId>(id)); element) element->visible = visible ? 1 : 0;
    };
    setVisible(WindowPetAttributesElementId::SimToggle, petUsed);
    setVisible(WindowPetAttributesElementId::SimReset, simOn);
    setVisible(WindowPetAttributesElementId::SimLevelMinus, simOn && sim.curLevel > sim.initLevel);
    setVisible(WindowPetAttributesElementId::SimLevelPlus, simOn && sim.curLevel < sim.maxLevel);
    constexpr WindowPetAttributesElementId minusIds[] {
        WindowPetAttributesElementId::SimAttrMinus0, WindowPetAttributesElementId::SimAttrMinus1,
        WindowPetAttributesElementId::SimAttrMinus2, WindowPetAttributesElementId::SimAttrMinus3,
        WindowPetAttributesElementId::SimAttrMinus4};
    constexpr WindowPetAttributesElementId addTextIds[] {
        WindowPetAttributesElementId::SimAddText0, WindowPetAttributesElementId::SimAddText1,
        WindowPetAttributesElementId::SimAddText2, WindowPetAttributesElementId::SimAddText3,
        WindowPetAttributesElementId::SimAddText4};
    for (std::int32_t attribute = 0; attribute < 5; ++attribute) {
        // 点过加点的属性常驻显示减点按钮与绿色已分配点数；减到0或重置后隐藏。
        const bool rowActive = simOn && sim.addBP[attribute] > 0;
        setVisible(minusIds[attribute], rowActive);
        setVisible(addTextIds[attribute], rowActive);
        if (rowActive) {
            if (auto* const textElement = currentWindow->FindElementById(static_cast<ElementId>(addTextIds[attribute])); textElement) {
                std::wstring addText = L"+" + std::to_wstring(sim.addBP[attribute]);
                textElement->data.text->text = addText;
                std::int32_t valueWidth = 0;
                if (auto* const valueElement = currentWindow->FindElementById(NativeElementKey(20 + attribute)); valueElement && valueElement->data.text) {
                    valueWidth = render::MeasureColoredText(valueElement->data.text->text, 12);
                }
                textElement->x = 90 + valueWidth + 2;
            }
        }
    }
    setVisible(WindowPetAttributesElementId::SimWatermark, simOn);
    setVisible(WindowPetAttributesElementId::SimStatus, simOn);
    setVisible(WindowPetAttributesElementId::SimConfirm, sim.confirmOpen && petUsed);
}

// 窗口17初始化仅采样名称/序号并发声，不代替窗口16的拖动槽初始化。
// 原函数：0x0048DAB0。
static std::int32_t WindowPetAttributes_Update(WindowInstance& callbackWindow, const std::int32_t value)
{
    auto& business = callbackWindow.ownerSession->UiFrame().native.business;
    auto& inputs = callbackWindow.ownerSession->UiFrame().native.inputs;
    WindowInstance* const currentWindow = &callbackWindow;
    if (!currentWindow) return 0;
    if (value == -1) {
        PetSimStateOf(callbackWindow.ownerSession) = PetSimState{};
        WindowPetDetail_SavePetSequences(*callbackWindow.ownerSession);
        WindowPetDetail_InitializeDraft(&callbackWindow);
        static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 56, 320));
        return 1;
    }
    if (business.selectedPetCC3E5C != business.previousPetCC4888) {
        PetSimStateOf(callbackWindow.ownerSession) = PetSimState{};
        WindowPetDetail_InitializeDraft(&callbackWindow);
    }
    business.previousPetCC4888 = business.selectedPetCC3E5C;
    if (WindowPetDetail_HasPetSequenceChanges(*callbackWindow.ownerSession) != 0 || WindowPetDetail_ReadDraftFlag(*callbackWindow.ownerSession) != 0) {
        WindowPetDetail_SavePetSequences(*callbackWindow.ownerSession);
        WindowPetDetail_InitializeDraft(&callbackWindow);
        WindowPetDetail_ResetDraftFlag(*callbackWindow.ownerSession);
        WindowInstance* const window = currentWindow;
        inputs.petNamePrototype.text = business.petNameDraftD45E74;
        const std::int32_t y = window->y;
        const std::int32_t x = window->x;
        static_cast<void>(WindowInput_ActivateElement(*callbackWindow.ownerSession, &inputs.petNamePrototype, x, y, 0));
    }
    const auto selected = std::bit_cast<std::int16_t>(
        callbackWindow.ownerSession->WorldScene().petPairs[business.selectedPetCC3E5C].index);
    if ((*callbackWindow.ownerSession->WorldScene().petRecords)[selected].used == 0) {
        currentWindow->state |= 0x8000u;
        static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 57, 320));
    }
    WindowPetAttributes_Refresh(&callbackWindow);
    return 1;
}

// 原函数：0x0048DD00。
static void WindowPetAttributes_Release(WindowInstance& releasedWindow)
{
    gPetSimStates.erase(releasedWindow.ownerSession);
    WindowInstance* const window = WindowRuntime_States(*releasedWindow.ownerSession)[WindowId_PetAttributes].window;
    if (window != nullptr) {
        WindowRuntime_States(*releasedWindow.ownerSession)[WindowId_PetDetail].x = window->x;
        WindowRuntime_States(*releasedWindow.ownerSession)[WindowId_PetDetail].y = window->y;
        WindowRuntime_States(*releasedWindow.ownerSession)[WindowId_PetSkills].x = window->x;
        WindowRuntime_States(*releasedWindow.ownerSession)[WindowId_PetSkills].y = window->y;
    }
}

// 原函数：0x0048E430。
static std::int32_t WindowPetAttributes_HandleButtons(WindowInstance& callbackWindow, const ElementId elementId, const std::int32_t state)
{
    auto& uiFrame = callbackWindow.ownerSession->UiFrame();
    auto& business = callbackWindow.ownerSession->UiFrame().native.business;
    auto& inputs = callbackWindow.ownerSession->UiFrame().native.inputs;
    const std::int32_t index = static_cast<std::int32_t>(elementId) - 1; // 原生业务索引，独立于元素排序。
    WindowInstance* const currentWindow = &callbackWindow;
    if (!currentWindow) return 0;
    std::int32_t consumed = 0;
    const auto setImage = [elementId, currentWindow](const std::int32_t image) {
        if (auto* const indexedElement = currentWindow->FindElementById(elementId); indexedElement) indexedElement->data.graphic->imageNo = image;
    };
    const auto petIndex = [&callbackWindow](const std::int32_t position) {
        return std::bit_cast<std::int16_t>(callbackWindow.ownerSession->WorldScene().petPairs[position].index);
    };
    switch (static_cast<WindowPetAttributesElementId>(elementId)) {
    case WindowPetAttributesElementId::HandleButtons:
        if ((state & MouseFlag_Hover) != 0) {
            setImage(0x3B570);
            uiFrame.hoverText = kPetRenameHint586D38;
            consumed = 1;
        } else {
            setImage(0x3B56E);
        }
        if ((state & MouseFlag_LDownEvent) != 0) {
            const std::wstring text = input::ContextText(inputs.petName);
            const std::wstring escapedText = input::EscapeTextAndNotify(text, 256);
            const std::int32_t position = business.selectedPetCC3E5C;
            const auto networkSession = callbackWindow.ownerSession->Connection().CaptureSession();
            const std::int16_t pet = petIndex(position);
            static_cast<void>(callbackWindow.ownerSession->Connection().RenamePetRequest(pet, escapedText));
            static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 78, 320));
            WindowChat_RestoreInput(*callbackWindow.ownerSession);
            if (text.empty()) {
                const std::int16_t selected = petIndex(business.selectedPetCC3E5C);
                const wchar_t* const name = (*callbackWindow.ownerSession->WorldScene().petRecords)[selected].name6AC.data();
                business.petNameDraftD45E74 = name;
                auto* const element15 = currentWindow->FindElementById(WindowPetAttributesElementId::Element15);
                if (element15) {
                    auto* const data = element15->data.text;
                    data->text = name;
                }
            }
            consumed = 1;
        }
        if ((state & MouseFlag_LHoldPhysical) != 0) {
            setImage(0x3B56F);
        }
        return consumed;
    case WindowPetAttributesElementId::HandleButtons_7:
        if ((state & MouseFlag_Hover) != 0) {
            setImage(0x3BAF9);
            uiFrame.hoverText = kPetPlaceHint586C14;
            consumed = 1;
        } else {
            setImage(0x3BAF7);
        }
        if ((state & MouseFlag_LDownEvent) != 0) {
            if (callbackWindow.ownerSession->WorldScene().petPairs[business.selectedPetCC3E5C].used != 0
                && (world::ReadPlayerActionFlags(*callbackWindow.ownerSession) & 0x80u) == 0
                && world::IsObservationSceneTransitionActive_440B50(*callbackWindow.ownerSession) == 0) {
                const std::int16_t pet = petIndex(business.selectedPetCC3E5C);
                const std::int32_t y = static_cast<std::int32_t>(callbackWindow.ownerSession->WorldScene().map.crypt->playerY);
                const std::int32_t x = static_cast<std::int32_t>(callbackWindow.ownerSession->WorldScene().map.crypt->playerX);
                const auto networkSession = callbackWindow.ownerSession->Connection().CaptureSession();
                static_cast<void>(callbackWindow.ownerSession->Connection().DropPetRequest(x, y, pet));
                static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 79, 320));
                const std::int16_t selected = petIndex(business.selectedPetCC3E5C);
                if ((*callbackWindow.ownerSession->WorldScene().petRecords)[selected].flags6AA == 2) {
                    WindowCraft_ResetItemSelection(*callbackWindow.ownerSession);
                }
            }
            consumed = 1;
        }
        if ((state & MouseFlag_LHoldPhysical) != 0) {
            setImage(0x3BAF8);
        }
        return consumed;
    case WindowPetAttributesElementId::HandleButtons_8:
    case WindowPetAttributesElementId::HandleButtons_9:
        if ((state & MouseFlag_Hover) != 0) {
            setImage(elementId == static_cast<ElementId>(WindowPetAttributesElementId::HandleButtons_8) ? 0x3B558 : 0x3B55B);
            uiFrame.hoverText = kPetSelectHint586D2C;
            consumed = 1;
        } else {
            setImage(elementId == static_cast<ElementId>(WindowPetAttributesElementId::HandleButtons_8) ? 0x3B556 : 0x3B559);
        }
        if ((state & MouseFlag_LDownEvent) != 0) {
            std::int32_t position = business.selectedPetCC3E5C;
            for (std::int32_t attempt = 0; attempt < 6; ++attempt) {
                if (elementId == static_cast<ElementId>(WindowPetAttributesElementId::HandleButtons_8)) {
                    --position;
                    if (position < 0) {
                        position = 4;
                    }
                } else {
                    ++position;
                    if (position >= 5) {
                        position = 0;
                    }
                }
                if ((*callbackWindow.ownerSession->WorldScene().petRecords)[petIndex(position)].used != 0) {
                    break;
                }
            }
            const std::int16_t selected = petIndex(position);
            business.selectedPetCC3E5C = position;
            const auto& pet = (*callbackWindow.ownerSession->WorldScene().petRecords)[selected];
            const wchar_t* const name = pet.name6BD[0] != '\0' ? pet.name6BD.data() : pet.name6AC.data();
            inputs.petNamePrototype.text = name;
            WindowInstance* const window = currentWindow;
            const std::int32_t y = window->y;
            const std::int32_t x = window->x;
            static_cast<void>(WindowInput_ActivateElement(*callbackWindow.ownerSession, &inputs.petNamePrototype, x, y, 0));
            static_cast<void>(WindowPetAttributes_Update(*currentWindow, -1));
            static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 51, 320));
            consumed = 1;
        }
        if ((state & MouseFlag_LHoldPhysical) != 0) {
            setImage(elementId == static_cast<ElementId>(WindowPetAttributesElementId::HandleButtons_8) ? 0x3B557 : 0x3B55A);
        }
        return consumed;
    case WindowPetAttributesElementId::HandleButtons_10:
    case WindowPetAttributesElementId::HandleButtons_11:
    case WindowPetAttributesElementId::HandleButtons_12:
    case WindowPetAttributesElementId::HandleButtons_13:
    case WindowPetAttributesElementId::HandleButtons_14:
        if (auto& sim = PetSimStateOf(callbackWindow.ownerSession); sim.active) {
            if ((state & MouseFlag_Hover) != 0) {
                setImage(0x3B53D);
                uiFrame.hoverText = L"分配点数至目前的能力数值。" /* 原常量参考：0x005863A4。 */;
                consumed = 1;
            } else {
                setImage(0x3B53B);
            }
            if ((state & (MouseFlag_LDownEvent | MouseFlag_LRepeatDown)) != 0) {
                const std::int32_t attribute = index - 9;
                if (sim.remainPoints > 0) {
                    ++sim.addBP[attribute];
                    PetSimRecalc(sim);
                    static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 68, 320));
                } else {
                    static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 55, 320));
                }
                return 1;
            }
            return consumed;
        }
        if ((state & MouseFlag_Hover) != 0) {
            setImage(0x3B53D);
            uiFrame.hoverText = L"分配点数至目前的能力数值。" /* 原常量参考：0x005863A4。 */;
            consumed = 1;
        } else {
            setImage(0x3B53B);
        }
        if ((state & (MouseFlag_LDownEvent | MouseFlag_LRepeatDown)) != 0) {
            const std::int32_t attribute = index - 9;
            const std::int32_t position = business.selectedPetCC3E5C;
            if (!world::IsValidPetIndex_51C410(position)) return 1;
            const auto networkSession = callbackWindow.ownerSession->Connection().CaptureSession();
            const std::int16_t pet = petIndex(position);
            if (!world::IsValidPetIndex_51C410(pet)) return 1;
            const auto& record = (*callbackWindow.ownerSession->WorldScene().petRecords)[pet];
            if (record.used == 0 || record.lvFlag6C <= 0
                || record.values70[attribute] >= WindowPetAttributes_AllocationLimit(record)) return 1;
            const auto result = callbackWindow.ownerSession->Connection().IncreasePetAttributeRequest(pet, attribute);
            if (result == network::SendResult::Queued) {
                static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 78, 320));
            }
            return 1;
        }
        return consumed;
    default:
        return 0;
    }
}

// 宠物模拟按钮：属性模拟/结束模拟、重置、等级加减与基本值减点。
static std::int32_t WindowPetAttributes_HandleSimButton(WindowInstance& callbackWindow, const ElementId elementId, const std::int32_t state)
{
    auto& uiFrame = callbackWindow.ownerSession->UiFrame();
    auto& business = callbackWindow.ownerSession->UiFrame().native.business;
    auto& sim = PetSimStateOf(callbackWindow.ownerSession);
    const auto id = static_cast<WindowPetAttributesElementId>(elementId);
    std::int32_t consumed = 0;
    // 元素实例化不复制原型 NEU01 图态字段，按钮三态在回调内按鼠标状态手动切换。
    const auto setImage = [&callbackWindow](const ElementId targetId, const std::int32_t image) {
        if (auto* const element = callbackWindow.FindElementById(targetId); element && element->data.graphic) {
            element->data.graphic->imageNo = image;
        }
    };
    const bool hover = (state & MouseFlag_Hover) != 0;
    const bool press = (state & (MouseFlag_LHoldPhysical | MouseFlag_LDownEvent)) != 0;
    switch (id) {
    case WindowPetAttributesElementId::SimToggle:
        setImage(elementId, sim.active ? (press ? 640140 : hover ? 640138 : 640139) : (press ? 640143 : hover ? 640141 : 640142));
        break;
    case WindowPetAttributesElementId::SimReset:
        setImage(elementId, press ? 640147 : hover ? 640145 : 640146);
        break;
    case WindowPetAttributesElementId::SimLevelMinus:
    case WindowPetAttributesElementId::SimAttrMinus0:
    case WindowPetAttributesElementId::SimAttrMinus1:
    case WindowPetAttributesElementId::SimAttrMinus2:
    case WindowPetAttributesElementId::SimAttrMinus3:
    case WindowPetAttributesElementId::SimAttrMinus4:
        setImage(elementId, press ? 0x3B53F : hover ? 0x3B540 : 0x3B53E);
        break;
    case WindowPetAttributesElementId::SimLevelPlus:
        setImage(elementId, press ? 0x3B53C : hover ? 0x3B53D : 0x3B53B);
        break;
    default:
        break;
    }
    switch (id) {
    case WindowPetAttributesElementId::SimToggle:
        if ((state & MouseFlag_Hover) != 0) {
            uiFrame.hoverText = sim.active ? L"取消宠物模拟。" : L"进行宠物模拟。";
            consumed = 1;
        }
        if ((state & MouseFlag_LDownEvent) != 0) {
            if (sim.active) {
                sim.active = false;
                sim.confirmOpen = false;
                sim.pending = false;
                sim.hoverRow = -1;
                static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 51, 320));
            } else if (!sim.pending) {
                sim.confirmOpen = true;
                sim.slot = business.selectedPetCC3E5C;
                static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 51, 320));
            }
            consumed = 1;
        }
        return consumed;
    case WindowPetAttributesElementId::SimReset:
        if ((state & MouseFlag_Hover) != 0) {
            uiFrame.hoverText = L"重置已分配点数。";
            consumed = 1;
        }
        if ((state & MouseFlag_LDownEvent) != 0 && sim.active) {
            sim.curLevel = sim.initLevel;
            for (std::int32_t attribute = 0; attribute < 5; ++attribute) sim.addBP[attribute] = 0;
            PetSimRecalc(sim);
            static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 51, 320));
            consumed = 1;
        }
        return consumed;
    case WindowPetAttributesElementId::SimLevelMinus:
        if ((state & MouseFlag_Hover) != 0) {
            uiFrame.hoverText = L"模拟等级下降。";
            consumed = 1;
        }
        if ((state & (MouseFlag_LDownEvent | MouseFlag_LRepeatDown)) != 0 && sim.active && sim.curLevel > sim.initLevel) {
            std::int32_t used = 0;
            for (std::int32_t attribute = 0; attribute < 5; ++attribute) used += sim.addBP[attribute];
            const std::int32_t nextAllowed = sim.curLevel - 1 - sim.initLevel;
            if (used <= nextAllowed) {
                --sim.curLevel;
                PetSimRecalc(sim);
                static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 68, 320));
            } else {
                static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 55, 320));
            }
            consumed = 1;
        }
        return consumed;
    case WindowPetAttributesElementId::SimLevelPlus:
        if ((state & MouseFlag_Hover) != 0) {
            uiFrame.hoverText = L"模拟等级提升。";
            consumed = 1;
        }
        if ((state & (MouseFlag_LDownEvent | MouseFlag_LRepeatDown)) != 0 && sim.active && sim.curLevel < sim.maxLevel) {
            ++sim.curLevel;
            PetSimRecalc(sim);
            static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 68, 320));
            consumed = 1;
        }
        return consumed;
    case WindowPetAttributesElementId::SimAttrMinus0:
    case WindowPetAttributesElementId::SimAttrMinus1:
    case WindowPetAttributesElementId::SimAttrMinus2:
    case WindowPetAttributesElementId::SimAttrMinus3:
    case WindowPetAttributesElementId::SimAttrMinus4: {
        if ((state & MouseFlag_Hover) != 0) {
            uiFrame.hoverText = L"减少分配到该能力的点数。";
            consumed = 1;
        }
        if ((state & (MouseFlag_LDownEvent | MouseFlag_LRepeatDown)) != 0 && sim.active) {
            const std::int32_t attribute = static_cast<std::int32_t>(id) - static_cast<std::int32_t>(WindowPetAttributesElementId::SimAttrMinus0);
            if (sim.addBP[attribute] > 0) {
                --sim.addBP[attribute];
                PetSimRecalc(sim);
                static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 68, 320));
            } else {
                static_cast<void>(audio::PlaySe_52C450(*callbackWindow.ownerSession, 55, 320));
            }
            consumed = 1;
        }
        return consumed;
    }
    default:
        return 0;
    }
}

// 属性模拟确认层：遮罩、说明文字、是/否按钮与点击处理（每次进入模拟都确认）。
static std::int32_t WindowPetAttributes_DrawSimConfirm(WindowInstance& callbackWindow, const ElementId, const std::int32_t)
{
    auto& session = *callbackWindow.ownerSession;
    auto& uiFrame = session.UiFrame();
    auto& business = session.UiFrame().native.business;
    auto& sim = PetSimStateOf(callbackWindow.ownerSession);
    if (!sim.confirmOpen) return 0;
    const std::int32_t ox = callbackWindow.x;
    const std::int32_t oy = callbackWindow.y;
    // 确认小窗：245300~245308 九宫格边框 + 半透明黑底（中心 245304），层 225 位于窗口内容之上、确认文字/按钮之下。
    cg::yobi::DrawNineGrid_49BE00(245300, static_cast<std::int16_t>(ox + 14), static_cast<std::int16_t>(oy + 88), 217, 152, 225, -1,
        std::bit_cast<std::int32_t>(std::uint32_t{0x80FFFFFF}), 74, 54);
    static constexpr const wchar_t* lines[] {
        L"因为宠物升级存在不可确定因素，模",
        L"拟结果与实际结果可能存在小额的误",
        L"差，请以实际结果为准。",
        L"点击“是”代表了解并接受，",
        L"点击“否”将取消本次模拟。",
    };
    static constexpr std::int32_t lineY[] {105, 119, 134, 163, 177};
    for (std::int32_t i = 0; i < 5; ++i) {
        static_cast<void>(render::DrawText_456780(static_cast<std::int16_t>(ox + 28), static_cast<std::int16_t>(oy + lineY[i]), 4, 12, 4,
            lines[i], 0, static_cast<std::int8_t>(uiFrame.hoverFramePaletteIndex)));
    }
    render::GraphicDescriptor16 descriptor {};
    descriptor.color = 0xFFFFFFFFu;
    descriptor.mixFlags = render::GraphicMixFlag_OriginalPalette;
    const bool hoverYes = HitTestMouseRect_5049A0(session, ox + 47, oy + 204, ox + 47 + 68, oy + 204 + 17, -1) != 0;
    const bool hoverNo = HitTestMouseRect_5049A0(session, ox + 133, oy + 204, ox + 133 + 68, oy + 204 + 17, -1) != 0;
    const bool leftDown = (static_cast<std::uint8_t>(platform::ReadSessionMouseEdgeButtons(session)) & platform::LegacyMouseEdge_LDown) != 0;
    std::int32_t yesImage = hoverYes ? 0x3BE4D : 0x3BE4B;
    std::int32_t noImage = hoverNo ? 0x3BE50 : 0x3BE4E;
    if (hoverYes) {
        uiFrame.hoverText = L"了解并接受，开始模拟。";
        if (leftDown) {
            yesImage = 0x3BE4C;
            sim.confirmOpen = false;
            sim.pending = true;
            sim.pendingSlot = business.selectedPetCC3E5C;
            const std::string packet = std::format("petSIM {}\n", business.selectedPetCC3E5C);
            static_cast<void>(session.Connection().SendPacket(packet.data(), static_cast<std::uint32_t>(packet.size())));
            static_cast<void>(audio::PlaySe_52C450(session, 51, 320));
        }
    } else if (hoverNo) {
        if (leftDown) {
            noImage = 0x3BE4F;
            sim.confirmOpen = false;
            static_cast<void>(audio::PlaySe_52C450(session, 51, 320));
        }
    }
    // 245323/245326 图档原点 dx=-33,dy=-9：参数需加回原点偏移，使绘制左上角对齐命中矩形 (47,204)/(133,204)。
    static_cast<void>(render::DrawGraphic(ox + 47 + 33, oy + 204 + 9, 226, yesImage, 0, &descriptor));
    static_cast<void>(render::DrawGraphic(ox + 133 + 33, oy + 204 + 9, 226, noImage, 0, &descriptor));
    render::ClearTextQueueTail_456D50(4);
    return 1;
}

} // namespace detail

// 服务端 petSIM 回包：宠物模拟基础数据；宠物名可为任意文本（包括 slotempty），不做特殊判断。
void WindowPetAttributes_HandleSimPacket(session::ClientSession& session, char** arguments)
{
    auto& sim = detail::PetSimStateOf(&session);
    if (!sim.pending) return;
    if (arguments == nullptr || arguments[1] == nullptr) {
        sim.pending = false;
        return;
    }
    std::int32_t values[12] {};
    for (std::int32_t i = 0; i < 12; ++i) {
        const char* const token = arguments[2 + i];
        values[i] = token != nullptr ? std::atoi(token) : 0;
    }
    if (values[0] <= 0 || values[1] <= 0) {
        sim.pending = false;
        return;
    }
    sim.initLevel = values[0];
    sim.maxLevel = values[1];
    for (std::int32_t i = 0; i < 5; ++i) {
        sim.initBP[i] = values[2 + i];
        sim.grade[i] = values[7 + i];
    }
    sim.curLevel = sim.initLevel;
    for (std::int32_t i = 0; i < 5; ++i) sim.addBP[i] = 0;
    sim.slot = sim.pendingSlot;
    sim.active = true;
    sim.confirmOpen = false;
    sim.pending = false;
    sim.hoverRow = -1;
    detail::PetSimRecalc(sim);
}

// 服务端 petSIMerr 错误回包：请求失败（如当前位置没有宠物），清除等待状态，不进入模拟。
void WindowPetAttributes_HandleSimError(session::ClientSession& session, char**)
{
    auto& sim = detail::PetSimStateOf(&session);
    if (!sim.pending) return;
    sim.pending = false;
    sim.pendingSlot = -1;
    sim.confirmOpen = false;
}

} // namespace cg::ui
