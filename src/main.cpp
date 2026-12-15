#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/modify/LevelEditorLayer.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/ui/ColorPickPopup.hpp>
#include <array>
#include <random>
#include <unordered_set>

using namespace geode::prelude;

static const float SPEEDS[] = { 251.16f, 311.58f, 387.42f, 468.f, 576.f };
static const char* SPEED_NAMES[] = { "0.5x", "1x", "2x", "3x", "4x" };

static const ccColor3B SALMON = { 236, 119, 98 };
static const char* GROUP_NAMES[] = { "Rotation", "Scale", "Position" };
static const int GROUP_FIRST[] = { 0, 2, 5 };
static const float WIDTH = 120.f;
static const float ROW = 16.f;
static const float HEADER = 12.f;
static const int MAIN_ROWS = 10;
static const int LIST_ROWS[] = { 6, 8, 9, 4, 9, 7, 6, 12, 5, 5 };
static const char* Z_LAYER_NAMES[] = { "B5", "B4", "B3", "B2", "B1", "Default", "T1", "T2", "T3", "T4" };
static const ZLayer Z_LAYER_VALUES[] = {
    ZLayer::B5, ZLayer::B4, ZLayer::B3, ZLayer::B2, ZLayer::B1,
    ZLayer::Default, ZLayer::T1, ZLayer::T2, ZLayer::T3, ZLayer::T4
};
static const char* GRADIENT_TARGETS[] = { "Rotation", "Scale" };
static const char* GRADIENT_ORDERS[] = { "Left to Right", "Right to Left", "Bottom to Top", "Top to Bottom" };
static const int FLAGS = 13;
static const int MIN_SIZE = 50;
static const int MAX_SIZE = 125;
static const int MIN_OPACITY = 20;
static const int MAX_OPACITY = 100;
static const int STEP = 5;
static const float ANIM_TIME = 0.12f;
static const float ANIM_DELAY = 0.01f;
static const float SLIDER_PAD = 10.f;
static const float SLIDER_W = WIDTH - SLIDER_PAD * 2;
static const float LEFT = 110.f;
static const int LABEL = 100;

static const int PRIORITY = -400;

// nested dropdown lists (see Fields::nests)
static const int NEST_DUP = 0;
static const int NEST_RANDOM = 1;
static const int NEST_PRESET = 2;
static const int PRESETS = 3;
static const float kPi = 3.14159265f;

static ccColor4F premul(ccColor3B c, GLubyte a) {
    float f = a / 255.f;
    return { c.r / 255.f * f, c.g / 255.f * f, c.b / 255.f * f, f };
}

static void fillRect(CCDrawNode* d, float x, float y, float w, float h, ccColor4F col) {
    CCPoint v[4] = { { x, y },{ x + w, y },{ x + w, y + h },{ x, y + h } };
    d->drawPolygon(v, 4, col, 0.f, { 0.f, 0.f, 0.f, 0.f });
}

struct BoxInfo {
    CCDrawNode* node;
    float w, h;
    ccColor3B color;
    GLubyte alpha;
};

static std::mt19937 RNG(std::random_device{}());

class DragHandle : public CCLayer {
public:
    std::function<bool(CCTouch*)> began;
    std::function<void(CCTouch*)> moved, ended;

    static DragHandle* create() {
        auto ret = new DragHandle;
        if (ret->init()) {
            ret->autorelease();
            ret->setTouchEnabled(true);
            return ret;
        }
        delete ret;
        return nullptr;
    }
    void registerWithTouchDispatcher() override {
        CCDirector::get()->getTouchDispatcher()->addTargetedDelegate(this, PRIORITY - 1, true);
    }
    bool ccTouchBegan(CCTouch* touch, CCEvent*) override { return began && began(touch); }
    void ccTouchMoved(CCTouch* touch, CCEvent*) override { moved(touch); }
    void ccTouchEnded(CCTouch* touch, CCEvent*) override { ended(touch); }
    void ccTouchCancelled(CCTouch* touch, CCEvent*) override { ended(touch); }
};

// The "Edit Extras" style switches of an object
static std::array<bool*, 16> extrasOf(GameObject* o) {
    return {
        &o->m_isDontFade, &o->m_isDontEnter, &o->m_hasNoEffects, &o->m_hasNoParticles,
        &o->m_hasNoGlow, &o->m_isNoTouch, &o->m_isHighDetail, &o->m_isPassable,
        &o->m_isHide, &o->m_isNonStickX, &o->m_isNonStickY, &o->m_isScaleStick,
        &o->m_isExtraSticky, &o->m_isDontBoostX, &o->m_isDontBoostY, &o->m_isIceBlock
    };
}

class $modify(ToolsUI, EditorUI) {
    struct Saved {
        Ref<GameObject> obj;
        CCPoint pos;
        float rotX, rotY, sx, sy;
        bool flipX, flipY;
        int mainColor = 0, detailColor = 0;
        std::vector<short> groups;
        int zOrder = 0;
        ZLayer zLayer{};
        std::array<bool, 16> extras{};
        bool gripSlope = false;
        ccHSVValue hsv[2]{};
        bool usesHSV[2]{};
    };
    struct Pair {
        Ref<GameObject> src, copy;
        CCPoint axis;
        bool horizontal;
    };
    // a dropdown whose rows each open their own list in a third column
    struct Nest {
        int index = -1;
        std::vector<CCNode*> subs;
        std::vector<CCMenuItemSpriteExtra*> parents;
    };
    struct Fields {
        CCNode* panel = nullptr;
        CCNode* body = nullptr;
        CCNode* header = nullptr;
        CCDrawNode* headerDraw = nullptr;
        bool headerDrawn = false;
        ccColor3B headerColor = { 0, 0, 0 };
        std::vector<std::pair<CCNode*, CCMenuItemSpriteExtra*>> dropdowns;
        std::vector<CCMenuItemSpriteExtra*> speeds;
        CCMenuItemSpriteExtra* mirrorParent = nullptr;
        CCMenuItemSpriteExtra* rulerParent = nullptr;
        CCMenuItemSpriteExtra* leftRight = nullptr;
        CCMenuItemSpriteExtra* upDown = nullptr;
        CCMenuItemSpriteExtra* rgbRow = nullptr;
        bool paste[FLAGS] = {};
        CCMenuItemSpriteExtra* flag[FLAGS] = {};
        CCMenuItemSpriteExtra* groupRow[3] = {};
        CCNode* subList[3] = {};
        int valuesIndex = -1;
        int settingsIndex = -1;
        CCNode* settingsList[3] = {};
        CCMenuItemSpriteExtra* sizeParent = nullptr;
        CCMenuItemSpriteExtra* opacityParent = nullptr;
        CCNode* sliderBack[2] = {};
        CCNode* sliderKnob[2] = {};
        CCLabelBMFont* sliderLabel[2] = {};
        int sliderValue[2] = { 100, 100 };
        int activeSlider = -1;
        float opacity = 1.f;
        std::vector<BoxInfo> boxes;
        bool locked = false;
        CCMenuItemSpriteExtra* lockRow = nullptr;
        CCMenuItemSpriteExtra* rulerRow = nullptr;
        CCMenuItemSpriteExtra* mirrorRow = nullptr;
        TextInput* colMin = nullptr;
        TextInput* colMax = nullptr;
        TextInput* gradStart = nullptr;
        TextInput* gradEnd = nullptr;
        CCMenuItemSpriteExtra* gradTargetRow = nullptr;
        CCMenuItemSpriteExtra* gradOrderRow = nullptr;
        int gradTarget = 0;
        std::vector<CCPoint> rowBase;
        float listShift = 0.f;
        bool closing = false;
        int closeAction = 0;
        TextInput* zMin = nullptr;
        TextInput* zMax = nullptr;
        CCMenuItemSpriteExtra* layerFromRow = nullptr;
        CCMenuItemSpriteExtra* layerToRow = nullptr;
        int layerFrom = 0;
        int layerTo = 9;
        int gradOrder = 0;
        int gradientIndex = -1;
        CCNode* gradSub[2] = {}; // 0 = target, 1 = order
        std::vector<CCMenuItemSpriteExtra*> gradTargets;
        std::vector<CCMenuItemSpriteExtra*> gradOrders;
        TextInput* copies = nullptr;
        TextInput* stepX = nullptr;
        TextInput* stepY = nullptr;
        TextInput* stepAngle = nullptr;
        TextInput* spiralAngle = nullptr;
        TextInput* spiralGrowth = nullptr;
        TextInput* gridCols = nullptr;
        TextInput* gridRows = nullptr;
        TextInput* gridGapX = nullptr;
        TextInput* gridGapY = nullptr;
        TextInput* waveStep = nullptr;
        TextInput* waveAmp = nullptr;
        TextInput* waveCycles = nullptr;
        TextInput* rotMin = nullptr;
        TextInput* rotMax = nullptr;
        TextInput* rotSnap = nullptr;
        TextInput* scaleMin = nullptr;
        TextInput* scaleMax = nullptr;
        Nest nests[3];
        std::vector<std::pair<std::string, TextInput*>> inputs;
        CCMenuItemSpriteExtra* presetRow[PRESETS] = {};
        int lastUndo = 0; // 0 = edit snapshots, 1 = duplicate
        std::vector<Ref<GameObject>> created;
        bool hasCopy = false;
        bool hidden = true;
        Saved clipboard;
        bool dragging = false;
        bool moved = false;
        CCPoint dragStart, panelStart;
        bool rgb = false;
        float hue = 0.f;
        std::vector<std::pair<CCLayerColor*, CCLabelBMFont*>> rows;
        CCDrawNode* draw = nullptr;
        CCLabelBMFont* info = nullptr;
        TextInput* rot = nullptr;
        TextInput* scale = nullptr;
        TextInput* move = nullptr;
        bool ruler = false;
        bool mirror = false;
        bool horizontal = false;
        bool hasAxis = false;
        int speed = 1;
        CCPoint axis;
        std::vector<Saved> undo;
        std::vector<Pair> pairs;
    };

    bool init(LevelEditorLayer * editor) {
        if (!EditorUI::init(editor)) return false;
        auto win = CCDirector::get()->getWinSize();
        m_fields->opacity = std::clamp(Mod::get()->getSavedValue<int>("menu-opacity", 100),
            MIN_OPACITY, MAX_OPACITY) / 100.f;
        m_fields->locked = Mod::get()->getSavedValue<bool>("locked", false);

        auto panel = CCNode::create();
        this->addChild(panel, 100);

        auto handle = DragHandle::create();
        handle->began = [this](CCTouch* t) { return dragBegan(t); };
        handle->moved = [this](CCTouch* t) { dragMoved(t); };
        handle->ended = [this](CCTouch* t) { dragEnded(t); };
        this->addChild(handle, 100);

        auto sliderHandle = DragHandle::create();
        sliderHandle->began = [this](CCTouch* t) { return sliderBegan(t); };
        sliderHandle->moved = [this](CCTouch* t) { if (m_fields->activeSlider >= 0) dragSlider(t); };
        sliderHandle->ended = [this](CCTouch*) { sliderEnded(); };
        this->addChild(sliderHandle, 100);
        m_fields->panel = panel;
        bool firstTime = !Mod::get()->getSavedValue<bool>("shown-once", false);
        Mod::get()->setSavedValue<bool>("shown-once", true);
        m_fields->hidden = !firstTime;
        panel->setVisible(firstTime);

        float left = LEFT;
        float y = win.height - 40.f - HEADER + ROW / 2;

        auto body = CCNode::create();
        panel->addChild(body);
        m_fields->body = body;

        auto header = CCNode::create();
        header->setContentSize({ WIDTH, HEADER });
        header->setPosition({ LEFT, win.height - 40.f - HEADER });
        auto headerDraw = CCDrawNode::create();
        header->addChild(headerDraw, -1);
        m_fields->headerDraw = headerDraw;
        auto title = CCLabelBMFont::create("- Merkzz Utils", "chatFont.fnt");
        title->setScale(0.55f);
        title->setAnchorPoint({ 0.f, 0.5f });
        title->setPosition({ 5.f, HEADER / 2 });
        header->addChild(title, 1, LABEL);
        panel->addChild(header);
        m_fields->header = header;

        panel->setScale(std::clamp(Mod::get()->getSavedValue<int>("menu-size", 100), MIN_SIZE, MAX_SIZE) / 100.f);
        this->movePanel({
            Mod::get()->getSavedValue<float>("window-x", 0.f),
            Mod::get()->getSavedValue<float>("window-y", 0.f)
            });

        auto menu = CCMenu::create();
        menu->setPosition({ 0.f, 0.f });
        body->addChild(menu);
        menu->setTouchPriority(PRIORITY);
        float side = LEFT + WIDTH + 1.f;
        float col3 = side + WIDTH + 1.f;

        auto addGroup = [&](char const* text, CCNode*& list, float& listY) {
            y -= ROW;
            auto parent = addRow(menu, text, LEFT, y, menu_selector(ToolsUI::onDropdown));
            list = CCNode::create();
            list->setVisible(false);
            body->addChild(list);
            listY = y;
            parent->setTag(static_cast<int>(m_fields->dropdowns.size()));
            m_fields->dropdowns.push_back({ list, parent });
            return parent;
            };
        auto listMenu = [](CCNode* list) {
            auto m = CCMenu::create();
            m->setPosition({ 0.f, 0.f });
            list->addChild(m);
            m->setTouchPriority(PRIORITY);
            return m;
            };

        CCNode* list = nullptr;
        float ly = 0.f;

        m_fields->rulerParent = addGroup("Ruler  >", list, ly);
        auto rulerMenu = listMenu(list);
        m_fields->rulerRow = addRow(rulerMenu, "Enable Ruler", side, ly, menu_selector(ToolsUI::onRuler));
        for (int i = 0; i < 5; i++) {
            auto item = addRow(rulerMenu, fmt::format("Speed {}", SPEED_NAMES[i]).c_str(),
                side, ly - (1 + i) * ROW, menu_selector(ToolsUI::onSpeed));
            item->setTag(i);
            m_fields->speeds.push_back(item);
        }
        setLit(m_fields->speeds[m_fields->speed], true);

        addGroup("Scatter  >", list, ly);
        auto scatterMenu = listMenu(list);
        makeRow(scatterMenu, "Scatter", side, ly, menu_selector(ToolsUI::onScatter));
        makeRow(scatterMenu, "Undo Scatter", side, ly - ROW, menu_selector(ToolsUI::onUndoScatter));
        ly -= ROW;
        auto makeInputAt = [&](CCNode* parent, float x, float y, char const* name, char const* value, float max) {
            auto back = makeBox(WIDTH, ROW, { 40, 40, 40 }, 240);
            back->setPosition({ x, y - ROW / 2 });
            parent->addChild(back);
            auto label = CCLabelBMFont::create(name, "chatFont.fnt");
            label->setScale(0.55f);
            label->setAnchorPoint({ 0.f, 0.5f });
            label->setPosition({ x + 5.f, y });
            parent->addChild(label);
            auto input = TextInput::create(80.f, "0");
            input->setCommonFilter(CommonFilter::Float);
            input->setString(Mod::get()->getSavedValue<std::string>(name, value));
            input->setMaxCharCount(5);
            input->setCallback([input, max, name](std::string const& text) {
                if (numFromString<float>(text).unwrapOr(0.f) > max) {
                    input->setString(fmt::format("{}", max));
                }
                Mod::get()->setSavedValue<std::string>(name, std::string(input->getString()));
                });
            input->setScale(0.48f);
            input->setPosition({ x + WIDTH - 24.f, y });
            parent->addChild(input);
            m_fields->inputs.push_back({ name, input });
            return input;
            };
        auto makeInput = [&](char const* name, char const* value, float max) {
            ly -= ROW;
            return makeInputAt(list, side, ly, name, value, max);
            };
        // opens the nested list n of the group that was just added
        auto newNest = [&](int nest) {
            m_fields->nests[nest].index = static_cast<int>(m_fields->dropdowns.size()) - 1;
            };
        // a row in the group's list that opens its own third column list
        auto addSub = [&](int nest, CCMenu* menu, CCNode* parentList, std::string const& text, float rowY) {
            auto& n = m_fields->nests[nest];
            int i = static_cast<int>(n.subs.size());
            auto parent = addRow(menu, text.c_str(), side, rowY, menu_selector(ToolsUI::onNested));
            parent->setTag(nest * 10 + i);
            auto sub = CCNode::create();
            sub->setVisible(false);
            parentList->addChild(sub);
            n.subs.push_back(sub);
            n.parents.push_back(parent);
            return sub;
            };
        m_fields->rot = makeInput("Rotate (0-180)", "180", 180.f);
        m_fields->scale = makeInput("Scale (0-1)", "0.2", 1.f);
        m_fields->move = makeInput("Move (0-300)", "10", 300.f);
        ly -= ROW;
        makeRow(scatterMenu, "Random Color", side, ly, menu_selector(ToolsUI::onRandomColor));
        m_fields->colMin = makeInput("Color Min", "1", 999.f);
        m_fields->colMax = makeInput("Color Max", "100", 999.f);

        addGroup("Duplicate  >", list, ly);
        newNest(NEST_DUP);
        auto dupMenu = listMenu(list);
        auto lineSub = addSub(NEST_DUP, dupMenu, list, "Line  >", ly);
        auto circleSub = addSub(NEST_DUP, dupMenu, list, "Circle  >", ly - ROW);
        auto spiralSub = addSub(NEST_DUP, dupMenu, list, "Spiral  >", ly - 2 * ROW);
        auto gridSub = addSub(NEST_DUP, dupMenu, list, "Grid  >", ly - 3 * ROW);
        auto waveSub = addSub(NEST_DUP, dupMenu, list, "Wave  >", ly - 4 * ROW);
        makeRow(dupMenu, "Undo Duplicate", side, ly - 5 * ROW, menu_selector(ToolsUI::onUndoDup));
        m_fields->copies = makeInputAt(list, side, ly - 6 * ROW, "Copies (1-50)", "3", 50.f);

        makeRow(listMenu(lineSub), "Duplicate Line", col3, ly, menu_selector(ToolsUI::onDupLine));
        m_fields->stepX = makeInputAt(lineSub, col3, ly - ROW, "Step X (blocks)", "2", 500.f);
        m_fields->stepY = makeInputAt(lineSub, col3, ly - 2 * ROW, "Step Y (blocks)", "0", 500.f);

        makeRow(listMenu(circleSub), "Duplicate Circle", col3, ly - ROW, menu_selector(ToolsUI::onDupCircle));
        m_fields->stepAngle = makeInputAt(circleSub, col3, ly - 2 * ROW, "Step Angle", "45", 360.f);

        makeRow(listMenu(spiralSub), "Duplicate Spiral", col3, ly - 2 * ROW, menu_selector(ToolsUI::onDupSpiral));
        m_fields->spiralAngle = makeInputAt(spiralSub, col3, ly - 3 * ROW, "Spiral Angle", "30", 360.f);
        m_fields->spiralGrowth = makeInputAt(spiralSub, col3, ly - 4 * ROW, "Growth (blocks)", "1", 100.f);

        makeRow(listMenu(gridSub), "Duplicate Grid", col3, ly - 3 * ROW, menu_selector(ToolsUI::onDupGrid));
        m_fields->gridCols = makeInputAt(gridSub, col3, ly - 4 * ROW, "Columns (1-20)", "3", 20.f);
        m_fields->gridRows = makeInputAt(gridSub, col3, ly - 5 * ROW, "Rows (1-20)", "3", 20.f);
        m_fields->gridGapX = makeInputAt(gridSub, col3, ly - 6 * ROW, "Gap X (blocks)", "2", 500.f);
        m_fields->gridGapY = makeInputAt(gridSub, col3, ly - 7 * ROW, "Gap Y (blocks)", "2", 500.f);

        makeRow(listMenu(waveSub), "Duplicate Wave", col3, ly - 4 * ROW, menu_selector(ToolsUI::onDupWave));
        m_fields->waveStep = makeInputAt(waveSub, col3, ly - 5 * ROW, "Wave Step X", "2", 500.f);
        m_fields->waveAmp = makeInputAt(waveSub, col3, ly - 6 * ROW, "Amplitude", "3", 500.f);
        m_fields->waveCycles = makeInputAt(waveSub, col3, ly - 7 * ROW, "Cycles", "1", 50.f);

        m_fields->mirrorParent = addGroup("Mirror  >", list, ly);
        auto mirrorMenu = listMenu(list);
        m_fields->mirrorRow = addRow(mirrorMenu, "Mirror On", side, ly, menu_selector(ToolsUI::onMirror));
        makeRow(mirrorMenu, "Set Axis", side, ly - ROW, menu_selector(ToolsUI::onSetAxis));
        m_fields->leftRight = addRow(mirrorMenu, "Left/Right", side, ly - 2 * ROW,
            menu_selector(ToolsUI::onLeftRight));
        m_fields->upDown = addRow(mirrorMenu, "Up/Down", side, ly - 3 * ROW,
            menu_selector(ToolsUI::onUpDown));
        setLit(m_fields->leftRight, true);

        addGroup("Align  >", list, ly);
        auto alignMenu = listMenu(list);
        char const* alignNames[] = { "Align Left", "Align Right", "Align Top", "Align Bottom",
            "Center X", "Center Y", "Distribute X", "Distribute Y" };
        for (int k = 0; k < 8; k++) {
            auto item = makeRow(alignMenu, alignNames[k], side, ly - (k + 1) * ROW,
                menu_selector(ToolsUI::onAlign));
            item->setTag(k);
        }
        makeRow(alignMenu, "Undo Align", side, ly, menu_selector(ToolsUI::onUndoScatter));

        addGroup("Gradient  >", list, ly);
        auto gradMenu = listMenu(list);
        makeRow(gradMenu, "Apply Gradient", side, ly, menu_selector(ToolsUI::onGradient));
        makeRow(gradMenu, "Undo Gradient", side, ly - ROW, menu_selector(ToolsUI::onUndoScatter));
        m_fields->gradTarget = std::clamp(Mod::get()->getSavedValue<int>("gradient-target", 0), 0, 1);
        m_fields->gradOrder = std::clamp(Mod::get()->getSavedValue<int>("gradient-order", 0), 0, 3);
        m_fields->gradientIndex = static_cast<int>(m_fields->dropdowns.size()) - 1;
        m_fields->gradTargetRow = addRow(gradMenu, "Target  >", side, ly - 2 * ROW,
            menu_selector(ToolsUI::onGradientList));
        m_fields->gradTargetRow->setTag(0);
        m_fields->gradOrderRow = addRow(gradMenu, "Order  >", side, ly - 3 * ROW,
            menu_selector(ToolsUI::onGradientList));
        m_fields->gradOrderRow->setTag(1);
        for (int i = 0; i < 2; i++) {
            auto sub = CCNode::create();
            sub->setVisible(false);
            list->addChild(sub);
            m_fields->gradSub[i] = sub;
            auto subMenu = listMenu(sub);
            for (int k = 0; k < (i == 0 ? 2 : 4); k++) {
                auto item = addRow(subMenu, i == 0 ? GRADIENT_TARGETS[k] : GRADIENT_ORDERS[k],
                    side + WIDTH + 1.f, ly - (2 + i + k) * ROW,
                    i == 0 ? menu_selector(ToolsUI::onGradientTarget)
                    : menu_selector(ToolsUI::onGradientOrder));
                item->setTag(k);
                (i == 0 ? m_fields->gradTargets : m_fields->gradOrders).push_back(item);
            }
        }
        updateGradientLabels();
        ly -= 3 * ROW;
        m_fields->gradStart = makeInput("Grad Start", "0", 9999.f);
        m_fields->gradEnd = makeInput("Grad End", "90", 9999.f);

        addGroup("Random  >", list, ly);
        newNest(NEST_RANDOM);
        auto randMenu = listMenu(list);
        auto zOrderSub = addSub(NEST_RANDOM, randMenu, list, "Z-Order  >", ly);
        auto zLayerSub = addSub(NEST_RANDOM, randMenu, list, "Z-Layer  >", ly - ROW);
        auto rotSub = addSub(NEST_RANDOM, randMenu, list, "Rotation  >", ly - 2 * ROW);
        auto scaleSub = addSub(NEST_RANDOM, randMenu, list, "Scale  >", ly - 3 * ROW);
        makeRow(randMenu, "Undo Random", side, ly - 4 * ROW, menu_selector(ToolsUI::onUndoScatter));

        makeRow(listMenu(zOrderSub), "Randomize Z-Order", col3, ly, menu_selector(ToolsUI::onRandomZOrder));
        m_fields->zMin = makeInputAt(zOrderSub, col3, ly - ROW, "Z-Order Min", "-5", 1000.f);
        m_fields->zMax = makeInputAt(zOrderSub, col3, ly - 2 * ROW, "Z-Order Max", "5", 1000.f);

        auto zLayerMenu = listMenu(zLayerSub);
        makeRow(zLayerMenu, "Randomize Z-Layer", col3, ly - ROW, menu_selector(ToolsUI::onRandomZLayer));
        m_fields->layerFrom = std::clamp(Mod::get()->getSavedValue<int>("z-layer-from", 0), 0, 9);
        m_fields->layerTo = std::clamp(Mod::get()->getSavedValue<int>("z-layer-to", 9), 0, 9);
        m_fields->layerFromRow = makeRow(zLayerMenu, "", col3, ly - 2 * ROW,
            menu_selector(ToolsUI::onLayerFrom));
        m_fields->layerToRow = makeRow(zLayerMenu, "", col3, ly - 3 * ROW,
            menu_selector(ToolsUI::onLayerTo));
        updateLayerLabels();

        makeRow(listMenu(rotSub), "Randomize Rotation", col3, ly - 2 * ROW, menu_selector(ToolsUI::onRandomRotation));
        m_fields->rotMin = makeInputAt(rotSub, col3, ly - 3 * ROW, "Rotation Min", "0", 360.f);
        m_fields->rotMax = makeInputAt(rotSub, col3, ly - 4 * ROW, "Rotation Max", "360", 360.f);
        m_fields->rotSnap = makeInputAt(rotSub, col3, ly - 5 * ROW, "Snap Angle", "0", 360.f);

        makeRow(listMenu(scaleSub), "Randomize Scale", col3, ly - 3 * ROW, menu_selector(ToolsUI::onRandomScale));
        m_fields->scaleMin = makeInputAt(scaleSub, col3, ly - 4 * ROW, "Scale Min", "0.5", 10.f);
        m_fields->scaleMax = makeInputAt(scaleSub, col3, ly - 5 * ROW, "Scale Max", "1.5", 10.f);

        addGroup("Values  >", list, ly);
        m_fields->valuesIndex = static_cast<int>(m_fields->dropdowns.size()) - 1;
        auto valueMenu = listMenu(list);
        makeRow(valueMenu, "Copy Values", side, ly, menu_selector(ToolsUI::onCopy));
        makeRow(valueMenu, "Paste Values", side, ly - ROW, menu_selector(ToolsUI::onPaste));
        makeRow(valueMenu, "Undo Paste", side, ly - 2 * ROW, menu_selector(ToolsUI::onUndoScatter));
        for (int i = 0; i < FLAGS; i++) {
            m_fields->paste[i] = Mod::get()->getSavedValue<bool>(
                fmt::format("flag-{}", i), i < 5);
        }
        float side2 = side + WIDTH + 1.f;
        for (int g = 0; g < 3; g++) {
            float rowY = ly - (3 + g) * ROW;
            auto parent = addRow(valueMenu, fmt::format("{}  >", GROUP_NAMES[g]).c_str(),
                side, rowY, menu_selector(ToolsUI::onSubList));
            parent->setTag(g);
            m_fields->groupRow[g] = parent;

            auto sub = CCNode::create();
            sub->setVisible(false);
            list->addChild(sub);
            m_fields->subList[g] = sub;
            auto subMenu = listMenu(sub);
            for (int axis = 0; axis < 2; axis++) {
                int index = GROUP_FIRST[g] + axis;
                auto item = addRow(subMenu, axis == 0 ? "X" : "Y", side2, rowY - axis * ROW,
                    menu_selector(ToolsUI::onValueToggle));
                item->setTag(index);
                m_fields->flag[index] = item;
            }
            auto both = makeRow(subMenu, "Both", side2, rowY - 2 * ROW,
                menu_selector(ToolsUI::onBoth));
            both->setTag(g);
        }
        char const* extra[] = { "Main Color", "Detail Color", "Group IDs", "Z-Order", "Extras", "HSV" };
        for (int k = 0; k < 6; k++) {
            auto item = addRow(valueMenu, extra[k], side, ly - (6 + k) * ROW,
                menu_selector(ToolsUI::onValueToggle));
            item->setTag(7 + k);
            m_fields->flag[7 + k] = item;
        }
        refreshValues();

        addGroup("Presets  >", list, ly);
        newNest(NEST_PRESET);
        auto presetMenu = listMenu(list);
        for (int p = 0; p < PRESETS; p++) {
            auto sub = addSub(NEST_PRESET, presetMenu, list, fmt::format("Preset {}  >", p + 1), ly - p * ROW);
            m_fields->presetRow[p] = m_fields->nests[NEST_PRESET].parents.back();
            auto subMenu = listMenu(sub);
            makeRow(subMenu, "Save Here", col3, ly - p * ROW, menu_selector(ToolsUI::onPresetSave))->setTag(p);
            makeRow(subMenu, "Load", col3, ly - (p + 1) * ROW, menu_selector(ToolsUI::onPresetLoad))->setTag(p);
            makeRow(subMenu, "Clear", col3, ly - (p + 2) * ROW, menu_selector(ToolsUI::onPresetClear))->setTag(p);
        }
        refreshPresets();

        addGroup("Settings  >", list, ly);
        m_fields->settingsIndex = static_cast<int>(m_fields->dropdowns.size()) - 1;
        auto settingsMenu = listMenu(list);
        auto colorParent = addRow(settingsMenu, "Menu Color  >", side, ly,
            menu_selector(ToolsUI::onSettingsList));
        colorParent->setTag(0);
        int size = std::clamp(Mod::get()->getSavedValue<int>("menu-size", 100), MIN_SIZE, MAX_SIZE);
        m_fields->sizeParent = addRow(settingsMenu,
            fmt::format("Menu Size: {}%  >", size).c_str(), side, ly - ROW,
            menu_selector(ToolsUI::onSettingsList));
        m_fields->sizeParent->setTag(1);
        int opacity = static_cast<int>(m_fields->opacity * 100.f + 0.5f);
        m_fields->opacityParent = addRow(settingsMenu,
            fmt::format("Menu Opacity: {}%  >", opacity).c_str(), side, ly - 2 * ROW,
            menu_selector(ToolsUI::onSettingsList));
        m_fields->opacityParent->setTag(2);
        m_fields->lockRow = addRow(settingsMenu, "Lock Position", side, ly - 3 * ROW,
            menu_selector(ToolsUI::onLock));
        setLit(m_fields->lockRow, m_fields->locked);

        float column3 = side + WIDTH + 1.f;
        for (int i = 0; i < 3; i++) {
            auto sub = CCNode::create();
            sub->setVisible(false);
            list->addChild(sub);
            m_fields->settingsList[i] = sub;
        }
        auto colorMenu = listMenu(m_fields->settingsList[0]);
        makeRow(colorMenu, "Pick Color...", column3, ly, menu_selector(ToolsUI::onColor));
        m_fields->rgbRow = addRow(colorMenu, "RGB Mode", column3, ly - ROW,
            menu_selector(ToolsUI::onRgb));
        m_fields->rgb = Mod::get()->getSavedValue<bool>("rgb", false);
        setLit(m_fields->rgbRow, m_fields->rgb);

        auto buildSlider = [&](int i, int value) {
            float rowY = ly - (1 + i) * ROW;
            auto back = makeBox(WIDTH, ROW * 2, { 40, 40, 40 }, 240);
            back->setPosition({ column3, rowY - ROW - ROW / 2 });
            m_fields->settingsList[1 + i]->addChild(back);
            m_fields->sliderBack[i] = back;

            auto label = CCLabelBMFont::create("", "chatFont.fnt");
            label->setScale(0.55f);
            label->setAnchorPoint({ 0.f, 0.5f });
            label->setPosition({ 5.f, ROW * 1.5f });
            back->addChild(label);
            m_fields->sliderLabel[i] = label;

            auto groove = makeBox(SLIDER_W, 3.f, { 90, 90, 90 });
            groove->setPosition({ SLIDER_PAD, ROW * 0.5f - 1.5f });
            back->addChild(groove);

            auto knob = makeBox(6.f, 11.f, { 255, 255, 255 });
            knob->ignoreAnchorPointForPosition(false);
            knob->setAnchorPoint({ 0.5f, 0.5f });
            back->addChild(knob, 1);
            m_fields->sliderKnob[i] = knob;

            m_fields->sliderValue[i] = value;
            setSlider(i, value);
            };
        buildSlider(0, size);
        buildSlider(1, opacity);

        bool open = Mod::get()->getSavedValue<bool>("window-open", false);
        body->setVisible(open);
        title->setString(open ? "- Merkzz Utils" : "+ Merkzz Utils");
        this->movePanel({
            Mod::get()->getSavedValue<float>("window-x", 0.f),
            Mod::get()->getSavedValue<float>("window-y", 0.f)
            });
        this->schedule(schedule_selector(ToolsUI::rainbow));
        if (open) restoreDropdown();
        applyOpacity();

        auto info = CCLabelBMFont::create("", "bigFont.fnt");
        info->setScale(0.28f);
        info->setAlignment(kCCTextAlignmentCenter);
        info->setPosition({ win.width / 2, win.height - 37.f });
        this->addChild(info, 100);
        m_fields->info = info;

        auto draw = CCDrawNode::create();
        editor->m_objectLayer->addChild(draw, 10000);
        m_fields->draw = draw;

        this->schedule(schedule_selector(ToolsUI::tick), 0.1f);
        return true;
    }

    void movePanel(CCPoint offset) {
        bool open = m_fields->body && m_fields->body->isVisible();
        float below = open ? MAIN_ROWS * ROW : 0.f;
        auto win = CCDirector::get()->getWinSize();
        auto bar = m_fields->header->getPosition();
        float k = m_fields->panel->getScale();
        offset.x = std::clamp(offset.x, -bar.x * k, win.width - (WIDTH + bar.x) * k);
        offset.y = std::clamp(offset.y, -(bar.y - below) * k, win.height - (HEADER + bar.y) * k);
        m_fields->panel->setPosition(offset);
    }

    bool dragBegan(CCTouch * touch) {
        if (CCScene::get()->getChildByType<FLAlertLayer>(0)) {
            m_fields->dragging = false;
            return false;
        }
        if (m_fields->panel && m_fields->header && m_fields->panel->isVisible()) {
            auto point = m_fields->panel->convertToNodeSpace(touch->getLocation());
            if (m_fields->header->boundingBox().containsPoint(point)) {
                m_fields->dragging = true;
                m_fields->moved = false;
                m_fields->dragStart = touch->getLocation();
                m_fields->panelStart = m_fields->panel->getPosition();
                return true;
            }
        }
        m_fields->dragging = false;
        return false;
    }

    void dragMoved(CCTouch * touch) {
        if (!m_fields->dragging || m_fields->locked) return;
        auto delta = touch->getLocation() - m_fields->dragStart;
        if (!m_fields->moved && ccpLength(delta) > 3.f) {
            m_fields->moved = true;
        }
        if (m_fields->moved) movePanel(m_fields->panelStart + delta);
    }

    void reopenDropdown() {
        int open = -1;
        for (int i = 0; i < static_cast<int>(m_fields->dropdowns.size()); i++) {
            if (m_fields->dropdowns[i].first->isVisible()) open = i;
        }
        if (open < 0) return;
        bool sub[3], set[3], grad[2];
        std::vector<bool> nest[3];
        for (int n = 0; n < 3; n++) {
            for (auto s : m_fields->nests[n].subs) nest[n].push_back(s->isVisible());
        }
        for (int i = 0; i < 2; i++) grad[i] = m_fields->gradSub[i]->isVisible();
        for (int i = 0; i < 3; i++) sub[i] = m_fields->subList[i]->isVisible();
        for (int i = 0; i < 3; i++) set[i] = m_fields->settingsList[i]->isVisible();
        showDropdown(open);
        if (open == m_fields->gradientIndex) {
            for (int i = 0; i < 2; i++) m_fields->gradSub[i]->setVisible(grad[i]);
            setLit(m_fields->gradTargetRow, grad[0]);
            setLit(m_fields->gradOrderRow, grad[1]);
        }
        if (open == m_fields->valuesIndex) {
            for (int i = 0; i < 3; i++) m_fields->subList[i]->setVisible(sub[i]);
        }
        if (open == m_fields->settingsIndex) {
            for (int i = 0; i < 3; i++) m_fields->settingsList[i]->setVisible(set[i]);
        }
        for (int n = 0; n < 3; n++) {
            if (open != m_fields->nests[n].index) continue;
            for (size_t k = 0; k < nest[n].size(); k++) {
                m_fields->nests[n].subs[k]->setVisible(nest[n][k]);
                setLit(m_fields->nests[n].parents[k], nest[n][k]);
            }
        }
    }

    void dragEnded(CCTouch * touch) {
        if (!m_fields->dragging) return;
        m_fields->dragging = false;
        if (!m_fields->moved) return toggleCollapse();
        reopenDropdown();
        auto position = m_fields->panel->getPosition();
        Mod::get()->setSavedValue<float>("window-x", position.x);
        Mod::get()->setSavedValue<float>("window-y", position.y);
    }

    void drawBox(BoxInfo & b) {
        b.node->clear();
        fillRect(b.node, 0.f, 0.f, b.w, b.h,
            premul(b.color, static_cast<GLubyte>(b.alpha * m_fields->opacity)));
    }

    CCDrawNode* makeBox(float w, float h, ccColor3B color, GLubyte alpha = 255) {
        auto node = CCDrawNode::create();
        node->setContentSize({ w, h });
        m_fields->boxes.push_back({ node, w, h, color, alpha });
        drawBox(m_fields->boxes.back());
        return node;
    }

    void applyOpacity() {
        for (auto& b : m_fields->boxes) drawBox(b);
        m_fields->headerDrawn = false;
        recolor();
    }

    CCMenuItemSpriteExtra* makeRow(CCMenu * menu, char const* text, float x, float y, SEL_MenuHandler callback) {
        auto bg = makeBox(WIDTH, ROW, { 40, 40, 40 }, 240);
        bg->ignoreAnchorPointForPosition(false);
        auto label = CCLabelBMFont::create(text, "chatFont.fnt");
        label->setScale(0.55f);
        label->setAnchorPoint({ 0.f, 0.5f });
        label->setPosition({ 5.f, ROW / 2 });
        bg->addChild(label, 1, LABEL);
        auto item = CCMenuItemSpriteExtra::create(bg, this, callback);
        item->m_scaleMultiplier = 1.f;
        item->setPosition({ x + WIDTH / 2, y });
        menu->addChild(item);
        return item;
    }

    CCMenuItemSpriteExtra* addRow(CCMenu * menu, char const* text, float x, float y, SEL_MenuHandler callback) {
        auto item = makeRow(menu, text, x, y, callback);
        auto bg = item->getNormalImage();
        auto stripe = CCLayerColor::create({ 80, 80, 80, 255 }, 2.f, ROW - 2.f);
        stripe->setPosition({ WIDTH - 3.f, 1.f });
        bg->addChild(stripe, 0, 0);
        auto label = static_cast<CCLabelBMFont*>(bg->getChildByTag(LABEL));
        m_fields->rows.push_back({ stripe, label });
        return item;
    }

    ccColor3B accent() {
        if (m_fields->rgb) {
            float h = m_fields->hue * 6.f;
            auto channel = [h](float offset) {
                float k = std::fmod(offset + h, 6.f);
                float v = 1.f - std::max(0.f, std::min({ k, 4.f - k, 1.f }));
                return static_cast<GLubyte>(v * 255);
                };
            return { channel(5.f), channel(3.f), channel(1.f) };
        }
        return Mod::get()->getSavedValue<ccColor3B>("menu-color", SALMON);
    }

    void rainbow(float dt) {
        if (!m_fields->rgb) return;
        m_fields->hue = std::fmod(m_fields->hue + dt * 0.2f, 1.f);
        recolor();
    }

    void recolor() {
        auto color = accent();
        auto last = m_fields->headerColor;
        if (!m_fields->headerDrawn || color.r != last.r || color.g != last.g || color.b != last.b) {
            m_fields->headerDrawn = true;
            m_fields->headerColor = color;
            m_fields->headerDraw->clear();
            fillRect(m_fields->headerDraw, 0.f, 0.f, WIDTH, HEADER,
                premul(color, static_cast<GLubyte>(255 * m_fields->opacity)));
        }
        for (auto& [stripe, label] : m_fields->rows) {
            bool on = stripe->getTag() == 1;
            stripe->setColor(on ? accent() : ccColor3B{ 80, 80, 80 });
            label->setColor(on ? accent() : ccColor3B{ 255, 255, 255 });
        }
    }

    CCNode* rowImage(CCObject * sender) {
        return static_cast<CCMenuItemSpriteExtra*>(sender)->getNormalImage();
    }

    void setLit(CCObject * item, bool on) {
        auto label = rowImage(item)->getChildByTag(LABEL);
        for (auto& [stripe, text] : m_fields->rows) {
            if (text == label) stripe->setTag(on ? 1 : 0);
        }
        recolor();
    }

    void onColor(CCObject*) {
        auto popup = ColorPickPopup::create(
            Mod::get()->getSavedValue<ccColor3B>("menu-color", SALMON));
        popup->setCallback([this](ccColor4B const& c) {
            Mod::get()->setSavedValue<ccColor3B>("menu-color", { c.r, c.g, c.b });
            m_fields->rgb = false;
            Mod::get()->setSavedValue<bool>("rgb", false);
            setLit(m_fields->rgbRow, false);
            });
        popup->show();
    }

    void onRgb(CCObject * sender) {
        m_fields->rgb = !m_fields->rgb;
        Mod::get()->setSavedValue<bool>("rgb", m_fields->rgb);
        setLit(sender, m_fields->rgb);
    }

    void slideIn(CCNode * node, float x, float y, float dx, float dy, float delay = 0.f) {
        node->stopAllActions();
        node->setPosition({ x + dx, y + dy });
        node->runAction(CCSequence::create(
            CCDelayTime::create(delay),
            CCEaseExponentialOut::create(CCMoveTo::create(ANIM_TIME, { x, y })),
            nullptr));
    }

    void slideOut(CCNode * node, float dx) {
        node->stopAllActions();
        node->runAction(CCSequence::create(
            CCEaseExponentialIn::create(CCMoveBy::create(ANIM_TIME, { dx, 0.f })),
            CCHide::create(),
            nullptr));
    }

    void ensureRowBase() {
        if (!m_fields->rowBase.empty()) return;
        for (auto& entry : m_fields->dropdowns) m_fields->rowBase.push_back(entry.second->getPosition());
    }

    void settleRows() {
        ensureRowBase();
        for (size_t i = 0; i < m_fields->dropdowns.size(); i++) {
            auto row = m_fields->dropdowns[i].second;
            row->stopAllActions();
            row->setPosition(m_fields->rowBase[i]);
            row->setScale(1.f);
        }
    }

    void animateRows() {
        ensureRowBase();
        auto& rows = m_fields->dropdowns;
        float start = m_fields->header->getPositionY() + HEADER / 2;
        for (size_t i = 0; i < rows.size(); i++) {
            auto row = rows[i].second;
            auto base = m_fields->rowBase[i];
            row->stopAllActions();
            row->setPosition({ base.x, start });
            row->setScaleY(0.f);
            row->runAction(CCSequence::create(
                CCDelayTime::create(ANIM_DELAY * static_cast<float>(i)),
                CCSpawn::create(
                    CCEaseExponentialOut::create(CCMoveTo::create(ANIM_TIME, base)),
                    CCEaseExponentialOut::create(CCScaleTo::create(ANIM_TIME, 1.f, 1.f)),
                    nullptr),
                nullptr));
        }
    }

    float retractRows() {
        ensureRowBase();
        auto& rows = m_fields->dropdowns;
        float start = m_fields->header->getPositionY() + HEADER / 2;
        size_t n = rows.size();
        for (size_t i = 0; i < n; i++) {
            auto row = rows[i].second;
            auto base = m_fields->rowBase[i];
            row->stopAllActions();
            row->runAction(CCSequence::create(
                CCDelayTime::create(ANIM_DELAY * static_cast<float>(n - 1 - i)),
                CCSpawn::create(
                    CCEaseExponentialIn::create(CCMoveTo::create(ANIM_TIME, { base.x, start })),
                    CCEaseExponentialIn::create(CCScaleTo::create(ANIM_TIME, 1.f, 0.f)),
                    nullptr),
                nullptr));
        }
        return ANIM_TIME + ANIM_DELAY * static_cast<float>(n);
    }

    void beginClose(int action) {
        m_fields->closing = true;
        m_fields->closeAction = action;
        showDropdown(-1, true);
        this->scheduleOnce(schedule_selector(ToolsUI::finishClose), retractRows() + 0.02f);
    }

    void finishClose(float) {
        settleRows();
        m_fields->closing = false;
        if (m_fields->closeAction == 1) {
            m_fields->hidden = true;
            m_fields->panel->setVisible(false);
        }
        else {
            m_fields->body->setVisible(false);
            recolor();
            movePanel(m_fields->panel->getPosition());
        }
    }

    void switchSub(CCNode * *lists, int target, int count = 3) {
        float dx = m_fields->listShift < 0.f ? 14.f : -14.f;
        for (int i = 0; i < count; i++) {
            auto sub = lists[i];
            if (i == target) {
                sub->setVisible(true);
                slideIn(sub, m_fields->listShift, sub->getPositionY(), dx, 0.f);
            }
            else if (sub->isVisible() && target < 0) {
                slideOut(sub, dx);
            }
            else {
                sub->stopAllActions();
                sub->setVisible(false);
            }
        }
    }

    void showDropdown(int index, bool animate = false) {
        auto win = CCDirector::get()->getWinSize();
        bool nested = index == m_fields->valuesIndex || index == m_fields->settingsIndex
            || index == m_fields->gradientIndex;
        for (auto& n : m_fields->nests) {
            if (index >= 0 && n.index == index) nested = true;
        }
        float columns = nested ? 3.f : 2.f;
        auto panel = m_fields->panel;
        float k = panel->getScale();
        float side = 0.f;
        m_fields->listShift = 0.f;
        if (index >= 0) {
            float right = panel->getPositionX() + (LEFT + WIDTH * columns + 2.f) * k;
            float left = panel->getPositionX() + (LEFT - WIDTH * (columns - 1.f) - 2.f) * k;
            if (right > win.width) {
                if (left >= 0.f) side = -(WIDTH * 2 + 2.f);
                else movePanel(panel->getPosition() - ccp(right - win.width, 0.f));
            }
        }
        m_fields->listShift = side;
        for (int i = 0; i < static_cast<int>(m_fields->dropdowns.size()); i++) {
            auto [list, parent] = m_fields->dropdowns[i];
            if (animate && index < 0 && list->isVisible()) {
                slideOut(list, list->getPositionX() < 0.f ? 14.f : -14.f);
                setLit(parent, (parent == m_fields->mirrorParent && m_fields->mirror)
                    || (parent == m_fields->rulerParent && m_fields->ruler));
                continue;
            }
            list->stopAllActions();
            list->setVisible(i == index);
            float shift = side;
            list->setPositionX(shift);
            float bottom = parent->getPositionY() - ROW / 2 - (LIST_ROWS[i] - 1) * ROW;
            list->setPositionY(std::max(0.f, -(panel->getPositionY() / k + bottom)));
            if (animate && i == index) {
                slideIn(list, shift, list->getPositionY(), shift < 0.f ? 14.f : -14.f, 0.f);
            }
            if (i == m_fields->gradientIndex) {
                for (auto sub : m_fields->gradSub) {
                    sub->stopAllActions();
                    sub->setVisible(false);
                    sub->setPositionX(shift);
                }
                setLit(m_fields->gradTargetRow, false);
                setLit(m_fields->gradOrderRow, false);
            }
            if (i == m_fields->valuesIndex) {
                for (auto sub : m_fields->subList) {
                    sub->stopAllActions();
                    sub->setVisible(false);
                    sub->setPositionX(shift);
                }
            }
            if (i == m_fields->settingsIndex) {
                for (auto sub : m_fields->settingsList) {
                    sub->stopAllActions();
                    sub->setVisible(false);
                    sub->setPositionX(shift);
                }
            }
            for (auto& n : m_fields->nests) {
                if (n.index != i) continue;
                for (size_t k = 0; k < n.subs.size(); k++) {
                    n.subs[k]->stopAllActions();
                    n.subs[k]->setVisible(false);
                    n.subs[k]->setPositionX(shift);
                    setLit(n.parents[k], false);
                }
            }
            bool mirrorOn = parent == m_fields->mirrorParent && m_fields->mirror;
            bool rulerOn = parent == m_fields->rulerParent && m_fields->ruler;
            setLit(parent, i == index || mirrorOn || rulerOn);
        }
    }

    void onDropdown(CCObject * sender) {
        if (m_fields->closing) return;
        settleRows();
        int index = static_cast<CCNode*>(sender)->getTag();
        bool open = m_fields->dropdowns[index].first->isVisible();
        showDropdown(open ? -1 : index, true);
        Mod::get()->setSavedValue<int>("last-dropdown", open ? -1 : index);
    }

    void onNested(CCObject * sender) {
        int tag = static_cast<CCNode*>(sender)->getTag();
        auto& n = m_fields->nests[tag / 10];
        int i = tag % 10;
        bool open = !n.subs[i]->isVisible();
        switchSub(n.subs.data(), open ? i : -1, static_cast<int>(n.subs.size()));
        for (int k = 0; k < static_cast<int>(n.parents.size()); k++) {
            setLit(n.parents[k], open && k == i);
        }
    }

    void refreshPresets() {
        for (int p = 0; p < PRESETS; p++) {
            bool used = Mod::get()->getSavedValue<bool>(fmt::format("preset-{}-used", p), false);
            setRowText(m_fields->presetRow[p], fmt::format("Preset {}: {}  >", p + 1, used ? "Saved" : "Empty"));
        }
    }

    void onPresetSave(CCObject * sender) {
        int slot = static_cast<CCNode*>(sender)->getTag();
        auto mod = Mod::get();
        for (auto& [name, input] : m_fields->inputs) {
            mod->setSavedValue<std::string>(fmt::format("preset-{}-{}", slot, name), std::string(input->getString()));
        }
        mod->setSavedValue<int>(fmt::format("preset-{}-gradient-target", slot), m_fields->gradTarget);
        mod->setSavedValue<int>(fmt::format("preset-{}-gradient-order", slot), m_fields->gradOrder);
        mod->setSavedValue<int>(fmt::format("preset-{}-z-layer-from", slot), m_fields->layerFrom);
        mod->setSavedValue<int>(fmt::format("preset-{}-z-layer-to", slot), m_fields->layerTo);
        for (int i = 0; i < FLAGS; i++) {
            mod->setSavedValue<bool>(fmt::format("preset-{}-flag-{}", slot, i), m_fields->paste[i]);
        }
        mod->setSavedValue<bool>(fmt::format("preset-{}-used", slot), true);
        refreshPresets();
        notify(fmt::format("Saved preset {}", slot + 1).c_str());
    }

    void onPresetLoad(CCObject * sender) {
        int slot = static_cast<CCNode*>(sender)->getTag();
        auto mod = Mod::get();
        if (!mod->getSavedValue<bool>(fmt::format("preset-{}-used", slot), false)) {
            return notify("This preset is empty");
        }
        for (auto& [name, input] : m_fields->inputs) {
            auto text = mod->getSavedValue<std::string>(
                fmt::format("preset-{}-{}", slot, name), std::string(input->getString()));
            input->setString(text);
            mod->setSavedValue<std::string>(name, text);
        }
        m_fields->gradTarget = std::clamp(mod->getSavedValue<int>(
            fmt::format("preset-{}-gradient-target", slot), m_fields->gradTarget), 0, 1);
        m_fields->gradOrder = std::clamp(mod->getSavedValue<int>(
            fmt::format("preset-{}-gradient-order", slot), m_fields->gradOrder), 0, 3);
        m_fields->layerFrom = std::clamp(mod->getSavedValue<int>(
            fmt::format("preset-{}-z-layer-from", slot), m_fields->layerFrom), 0, 9);
        m_fields->layerTo = std::clamp(mod->getSavedValue<int>(
            fmt::format("preset-{}-z-layer-to", slot), m_fields->layerTo), 0, 9);
        mod->setSavedValue<int>("gradient-target", m_fields->gradTarget);
        mod->setSavedValue<int>("gradient-order", m_fields->gradOrder);
        mod->setSavedValue<int>("z-layer-from", m_fields->layerFrom);
        mod->setSavedValue<int>("z-layer-to", m_fields->layerTo);
        for (int i = 0; i < FLAGS; i++) {
            setFlag(i, mod->getSavedValue<bool>(fmt::format("preset-{}-flag-{}", slot, i), m_fields->paste[i]));
        }
        updateGradientLabels();
        updateLayerLabels();
        refreshValues();
        notify(fmt::format("Loaded preset {}", slot + 1).c_str());
    }

    void onPresetClear(CCObject * sender) {
        int slot = static_cast<CCNode*>(sender)->getTag();
        Mod::get()->setSavedValue<bool>(fmt::format("preset-{}-used", slot), false);
        refreshPresets();
        notify(fmt::format("Cleared preset {}", slot + 1).c_str());
    }

    void chooseDirection(bool horizontal) {
        m_fields->horizontal = horizontal;
        setLit(m_fields->leftRight, !horizontal);
        setLit(m_fields->upDown, horizontal);
    }

    void onLeftRight(CCObject*) { chooseDirection(false); }
    void onUpDown(CCObject*) { chooseDirection(true); }

    void onKeybind() {
        if (m_fields->closing) return;
        if (!m_fields->hidden) {
            if (m_fields->body->isVisible() && m_fields->panel->isVisible()) return beginClose(1);
            m_fields->hidden = true;
            m_fields->panel->setVisible(false);
            showDropdown(-1);
            return;
        }
        m_fields->hidden = false;
        m_fields->panel->setVisible(m_editorLayer->m_playbackMode != PlaybackMode::Playing);
        if (!m_fields->body->isVisible()) toggleCollapse();
        else {
            settleRows();
            animateRows();
            restoreDropdown(true);
        }
    }

    void keyRuler() {
        onRuler(m_fields->rulerRow);
        notify(m_fields->ruler ? "Ruler: On" : "Ruler: Off");
    }

    void keyMirror() {
        onMirror(m_fields->mirrorRow);
        notify(m_fields->mirror ? "Mirror: On" : "Mirror: Off");
    }

    void keyScatter() {
        onScatter(nullptr);
    }

    void keyUndo() {
        if (m_fields->lastUndo == 1 && !m_fields->created.empty()) {
            onUndoDup(nullptr);
            return notify("Undid duplicate");
        }
        if (m_fields->undo.empty()) return notify("Nothing to undo");
        onUndoScatter(nullptr);
        notify("Undid last edit");
    }

    void keyDuplicate() {
        duplicateSelection(std::clamp(Mod::get()->getSavedValue<int>("last-duplicate", 0), 0, 4));
    }

    void keyGradient() {
        onGradient(nullptr);
    }

    void restoreDropdown(bool animate = false) {
        int last = Mod::get()->getSavedValue<int>("last-dropdown", -1);
        if (last >= 0 && last < static_cast<int>(m_fields->dropdowns.size())) showDropdown(last, animate);
    }

    void toggleCollapse() {
        if (m_fields->closing) return;
        bool show = !m_fields->body->isVisible();
        Mod::get()->setSavedValue<bool>("window-open", show);
        static_cast<CCLabelBMFont*>(m_fields->header->getChildByTag(LABEL))
            ->setString(show ? "- Merkzz Utils" : "+ Merkzz Utils");
        if (!show) return beginClose(0);
        m_fields->body->setVisible(true);
        showDropdown(-1);
        movePanel(m_fields->panel->getPosition());
        animateRows();
        restoreDropdown(true);
    }

    std::vector<GameObject*> selection() {
        std::vector<GameObject*> out;
        auto arr = this->getSelectedObjects();
        if (!arr) return out;
        for (unsigned int i = 0; i < arr->count(); i++) {
            out.push_back(static_cast<GameObject*>(arr->objectAtIndex(i)));
        }
        return out;
    }

    std::unordered_set<CCObject*> levelObjects() {
        std::unordered_set<CCObject*> out;
        auto arr = m_editorLayer->m_objects;
        for (unsigned int i = 0; i < arr->count(); i++) {
            out.insert(arr->objectAtIndex(i));
        }
        return out;
    }

    void onRuler(CCObject * sender) {
        m_fields->ruler = !m_fields->ruler;
        setLit(sender, m_fields->ruler);
    }

    void onSpeed(CCObject * sender) {
        m_fields->speed = static_cast<CCNode*>(sender)->getTag();
        for (int i = 0; i < 5; i++) {
            setLit(m_fields->speeds[i], i == m_fields->speed);
        }
    }

    std::vector<short> groupsOf(GameObject * obj) {
        std::vector<short> out;
        if (!obj->m_groups) return out;
        auto raw = reinterpret_cast<short*>(obj->m_groups);
        for (int i = 0; i < obj->m_groupCount; i++) out.push_back(raw[i]);
        return out;
    }

    void applyGroups(GameObject * obj, std::vector<short> const& want) {
        auto have = groupsOf(obj);
        for (auto g : have) {
            if (std::find(want.begin(), want.end(), g) == want.end()) obj->removeFromGroup(g);
        }
        for (auto g : want) {
            if (std::find(have.begin(), have.end(), g) == have.end()) obj->addToGroup(g);
        }
    }

    Saved snapshot(GameObject * obj) {
        Saved s;
        s.obj = obj;
        s.pos = obj->getPosition();
        s.rotX = obj->getRotationX();
        s.rotY = obj->getRotationY();
        s.sx = obj->m_scaleX;
        s.sy = obj->m_scaleY;
        s.flipX = obj->isFlipX();
        s.flipY = obj->isFlipY();
        s.mainColor = obj->getMainColorMode();
        s.detailColor = obj->getSecondaryColorMode();
        s.groups = groupsOf(obj);
        s.zOrder = obj->m_zOrder;
        s.zLayer = obj->m_zLayer;
        auto flags = extrasOf(obj);
        for (size_t i = 0; i < flags.size(); i++) s.extras[i] = *flags[i];
        s.gripSlope = obj->m_isGripSlope;
        // 0 = main colour, 1 = detail colour
        GJSpriteColor* colors[2] = { obj->m_baseColor, obj->m_detailColor };
        for (int i = 0; i < 2; i++) {
            if (!colors[i]) continue;
            s.hsv[i] = colors[i]->m_hsv;
            s.usesHSV[i] = colors[i]->m_usesHSV;
        }
        return s;
    }

    void setExtras(GameObject * obj, Saved const& from) {
        auto flags = extrasOf(obj);
        for (size_t i = 0; i < flags.size(); i++) *flags[i] = from.extras[i];
        obj->m_isGripSlope = from.gripSlope;
    }

    void setHSV(GameObject * obj, Saved const& from) {
        GJSpriteColor* colors[2] = { obj->m_baseColor, obj->m_detailColor };
        for (int i = 0; i < 2; i++) {
            // skip objects that don't have this colour channel
            if (!colors[i]) continue;
            colors[i]->m_hsv = from.hsv[i];
            colors[i]->m_usesHSV = from.usesHSV[i];
        }
        obj->updateObjectEditorColor();
    }

    void restore(Saved & s) {
        s.obj->setRotationX(s.rotX);
        s.obj->setRotationY(s.rotY);
        s.obj->updateCustomScaleX(s.sx);
        s.obj->updateCustomScaleY(s.sy);
        s.obj->setFlipX(s.flipX);
        s.obj->setFlipY(s.flipY);
        this->moveObject(s.obj, s.pos - s.obj->getPosition());
        bool colorChanged = s.obj->getMainColorMode() != s.mainColor
            || s.obj->getSecondaryColorMode() != s.detailColor;
        s.obj->setMainColorMode(s.mainColor);
        s.obj->setSecondaryColorMode(s.detailColor);
        if (colorChanged) s.obj->updateObjectEditorColor();
        applyGroups(s.obj, s.groups);
        s.obj->m_zOrder = s.zOrder;
        s.obj->m_zLayer = s.zLayer;
        setExtras(s.obj, s);
        setHSV(s.obj, s);
    }

    void notify(char const* text) {
        Notification::create(text)->show();
    }

    void refreshValues() {
        for (int i = 0; i < FLAGS; i++) {
            if (m_fields->flag[i]) setLit(m_fields->flag[i], m_fields->paste[i]);
        }
        for (int g = 0; g < 3; g++) {
            int i = GROUP_FIRST[g];
            setLit(m_fields->groupRow[g], m_fields->paste[i] || m_fields->paste[i + 1]);
        }
    }

    void setFlag(int i, bool on) {
        m_fields->paste[i] = on;
        Mod::get()->setSavedValue<bool>(fmt::format("flag-{}", i), on);
    }

    void onValueToggle(CCObject * sender) {
        int i = static_cast<CCNode*>(sender)->getTag();
        setFlag(i, !m_fields->paste[i]);
        refreshValues();
    }

    void onBoth(CCObject * sender) {
        int i = GROUP_FIRST[static_cast<CCNode*>(sender)->getTag()];
        bool on = !(m_fields->paste[i] && m_fields->paste[i + 1]);
        setFlag(i, on);
        setFlag(i + 1, on);
        refreshValues();
    }

    void onSettingsList(CCObject * sender) {
        int index = static_cast<CCNode*>(sender)->getTag();
        bool open = !m_fields->settingsList[index]->isVisible();
        switchSub(m_fields->settingsList, open ? index : -1);
    }

    void setSlider(int i, int value) {
        int lo = i == 0 ? MIN_SIZE : MIN_OPACITY;
        int hi = i == 0 ? MAX_SIZE : MAX_OPACITY;
        float t = (value - lo) / static_cast<float>(hi - lo);
        m_fields->sliderKnob[i]->setPosition({ SLIDER_PAD + t * SLIDER_W, ROW * 0.5f });
        m_fields->sliderLabel[i]->setString(
            fmt::format("{}: {}%", i == 0 ? "Size" : "Opacity", value).c_str());
    }

    bool sliderBegan(CCTouch * touch) {
        if (CCScene::get()->getChildByType<FLAlertLayer>(0)) return false;
        for (int i = 0; i < 2; i++) {
            auto back = m_fields->sliderBack[i];
            if (!back) continue;
            bool shown = true;
            for (CCNode* n = back; n; n = n->getParent()) {
                if (!n->isVisible()) { shown = false; break; }
            }
            if (!shown) continue;
            auto point = back->convertToNodeSpace(touch->getLocation());
            if (!CCRect(0.f, 0.f, WIDTH, ROW * 2).containsPoint(point)) continue;
            m_fields->activeSlider = i;
            dragSlider(touch);
            return true;
        }
        return false;
    }

    void dragSlider(CCTouch * touch) {
        int i = m_fields->activeSlider;
        int lo = i == 0 ? MIN_SIZE : MIN_OPACITY;
        int hi = i == 0 ? MAX_SIZE : MAX_OPACITY;
        auto point = m_fields->sliderBack[i]->convertToNodeSpace(touch->getLocation());
        float t = std::clamp((point.x - SLIDER_PAD) / SLIDER_W, 0.f, 1.f);
        int steps = static_cast<int>(std::round(t * (hi - lo) / STEP));
        int value = lo + steps * STEP;
        m_fields->sliderValue[i] = value;
        setSlider(i, value);
        if (i == 1) {
            m_fields->opacity = value / 100.f;
            applyOpacity();
        }
    }

    void sliderEnded() {
        int i = m_fields->activeSlider;
        if (i < 0) return;
        m_fields->activeSlider = -1;
        if (i == 0) return applySize();
        int value = m_fields->sliderValue[1];
        Mod::get()->setSavedValue<int>("menu-opacity", value);
        auto label = rowImage(m_fields->opacityParent)->getChildByTag(LABEL);
        static_cast<CCLabelBMFont*>(label)->setString(
            fmt::format("Menu Opacity: {}%  >", value).c_str());
    }

    void applySize() {
        int size = m_fields->sliderValue[0];
        auto panel = m_fields->panel;
        float before = panel->getScale();
        float after = size / 100.f;
        if (std::abs(before - after) < 0.0001f) return;
        auto offset = panel->getPosition() + m_fields->header->getPosition() * (before - after);
        panel->setScale(after);
        movePanel(offset);
        Mod::get()->setSavedValue<int>("menu-size", size);
        Mod::get()->setSavedValue<float>("window-x", panel->getPositionX());
        Mod::get()->setSavedValue<float>("window-y", panel->getPositionY());
        auto label = rowImage(m_fields->sizeParent)->getChildByTag(LABEL);
        static_cast<CCLabelBMFont*>(label)->setString(
            fmt::format("Menu Size: {}%  >", size).c_str());
    }

    void onLock(CCObject * sender) {
        m_fields->locked = !m_fields->locked;
        Mod::get()->setSavedValue<bool>("locked", m_fields->locked);
        setLit(sender, m_fields->locked);
    }

    void onSubList(CCObject * sender) {
        int g = static_cast<CCNode*>(sender)->getTag();
        bool open = !m_fields->subList[g]->isVisible();
        switchSub(m_fields->subList, open ? g : -1);
    }

    void onCopy(CCObject*) {
        auto objects = selection();
        if (objects.size() != 1) return notify("Select 1 object to copy from");
        m_fields->clipboard = snapshot(objects[0]);
        m_fields->hasCopy = true;
        notify("Values copied");
    }

    void onPaste(CCObject*) {
        auto objects = selection();
        if (!m_fields->hasCopy) return notify("Copy values first");
        if (objects.empty()) return notify("Select objects to paste onto");
        auto& from = m_fields->clipboard;
        auto& paste = m_fields->paste;
        startUndo();
        for (auto obj : objects) {
            m_fields->undo.push_back(snapshot(obj));
            if (paste[0]) obj->setRotationX(from.rotX);
            if (paste[1]) obj->setRotationY(from.rotY);
            if (paste[2]) obj->updateCustomScaleX(from.sx);
            if (paste[3]) obj->updateCustomScaleY(from.sy);
            obj->setFlipX(from.flipX);
            obj->setFlipY(from.flipY);
            auto pos = obj->getPosition();
            CCPoint target = { paste[5] ? from.pos.x : pos.x, paste[6] ? from.pos.y : pos.y };
            this->moveObject(obj, target - pos);
            if (paste[7]) obj->setMainColorMode(from.mainColor);
            if (paste[8]) obj->setSecondaryColorMode(from.detailColor);
            if (paste[7] || paste[8]) obj->updateObjectEditorColor();
            if (paste[9]) applyGroups(obj, from.groups);
            if (paste[10]) {
                obj->m_zOrder = from.zOrder;
                obj->m_zLayer = from.zLayer;
            }
            if (paste[11]) setExtras(obj, from);
            if (paste[12]) setHSV(obj, from);
        }
    }

    float read(TextInput * input) {
        return std::abs(numFromString<float>(input->getString()).unwrapOr(0.f));
    }

    void onScatter(CCObject*) {
        auto objects = selection();
        if (objects.empty()) return;

        static std::mt19937 rng(std::random_device{}());
        auto rand = [](float range) {
            return std::uniform_real_distribution<float>(-1.f, 1.f)(rng) * range;
            };
        float rot = read(m_fields->rot);
        float scale = read(m_fields->scale);
        float move = read(m_fields->move);

        startUndo();
        for (auto obj : objects) {
            m_fields->undo.push_back(
                snapshot(obj));
            float factor = std::max(0.1f, 1.f + rand(scale));
            obj->setRotation(obj->getRotation() + rand(rot));
            obj->updateCustomScaleX(obj->m_scaleX * factor);
            obj->updateCustomScaleY(obj->m_scaleY * factor);
            this->moveObject(obj, { rand(move), rand(move) });
        }
    }

    void startUndo() {
        m_fields->undo.clear();
        m_fields->lastUndo = 0;
    }

    void onUndoScatter(CCObject*) {
        auto alive = levelObjects();
        for (auto& s : m_fields->undo) {
            if (!alive.count(s.obj.data())) continue;
            restore(s);
        }
        m_fields->undo.clear();
    }

    float readSigned(TextInput * input) {
        return numFromString<float>(input->getString()).unwrapOr(0.f);
    }

    void onRandomColor(CCObject*) {
        auto objects = selection();
        if (objects.empty()) return notify("Select objects first");
        int lo = std::clamp(static_cast<int>(read(m_fields->colMin)), 0, 999);
        int hi = std::clamp(static_cast<int>(read(m_fields->colMax)), 0, 999);
        if (lo > hi) std::swap(lo, hi);
        startUndo();
        for (auto obj : objects) {
            m_fields->undo.push_back(snapshot(obj));
            obj->setMainColorMode(std::uniform_int_distribution<int>(lo, hi)(RNG));
            obj->updateObjectEditorColor();
        }
    }

    // 0 = line, 1 = circle, 2 = spiral, 3 = grid, 4 = wave
    void duplicateSelection(int mode) {
        auto objects = selection();
        if (objects.empty()) return notify("Select objects to duplicate");
        int count = std::clamp(static_cast<int>(read(m_fields->copies)), 1, 50);
        float stepX = readSigned(m_fields->stepX) * 30.f;
        float stepY = readSigned(m_fields->stepY) * 30.f;
        float angle = readSigned(m_fields->stepAngle);
        float spiralAngle = readSigned(m_fields->spiralAngle);
        float spiralGrowth = readSigned(m_fields->spiralGrowth) * 30.f;
        float gapX = readSigned(m_fields->gridGapX) * 30.f;
        float gapY = readSigned(m_fields->gridGapY) * 30.f;
        float waveStep = readSigned(m_fields->waveStep) * 30.f;
        float waveAmp = readSigned(m_fields->waveAmp) * 30.f;
        float waveCycles = read(m_fields->waveCycles);
        int cols = std::clamp(static_cast<int>(read(m_fields->gridCols)), 1, 20);
        int rows = std::clamp(static_cast<int>(read(m_fields->gridRows)), 1, 20);
        if (mode == 3) {
            // every cell of the grid except the one the selection already sits in
            count = cols * rows - 1;
            if (count < 1) return notify("The grid needs at least 2 cells");
        }

        auto bounds = [](std::vector<GameObject*> const& list) {
            CCPoint lo = list[0]->getPosition(), hi = lo;
            for (auto o : list) {
                auto p = o->getPosition();
                lo = CCPoint(std::min(lo.x, p.x), std::min(lo.y, p.y));
                hi = CCPoint(std::max(hi.x, p.x), std::max(hi.y, p.y));
            }
            return (lo + hi) / 2.f;
            };
        auto source = CCArray::create();
        for (auto o : objects) source->addObject(o);
        CCPoint center = bounds(objects);
        auto data = this->copyObjects(source, true, true);

        m_fields->created.clear();
        m_fields->lastUndo = 1;
        Mod::get()->setSavedValue<int>("last-duplicate", mode);
        for (int k = 1; k <= count; k++) {
            auto made = this->pasteObjects(data, true, true);
            if (!made) continue;
            std::vector<GameObject*> list;
            for (auto obj : CCArrayExt<GameObject*>(made)) list.push_back(obj);
            if (list.empty()) continue;
            CCPoint shift = center - bounds(list);
            for (auto obj : list) {
                auto pos = obj->getPosition();
                CCPoint target = pos + shift;
                switch (mode) {
                case 1: {
                    float radians = angle * k * kPi / 180.f;
                    auto d = pos + shift - center;
                    target = center + CCPoint{
                        d.x * std::cos(radians) - d.y * std::sin(radians),
                        d.x * std::sin(radians) + d.y * std::cos(radians)
                    };
                    obj->setRotation(obj->getRotation() - angle * k);
                    break;
                }
                case 2: {
                    float radians = spiralAngle * k * kPi / 180.f;
                    float radius = spiralGrowth * k;
                    target = target + CCPoint{ std::cos(radians) * radius, std::sin(radians) * radius };
                    break;
                }
                case 3:
                    target = target + CCPoint{ gapX * (k % cols), gapY * (k / cols) };
                    break;
                case 4: {
                    float phase = 2.f * kPi * waveCycles * k / count;
                    target = target + CCPoint{ waveStep * k, waveAmp * std::sin(phase) };
                    break;
                }
                default:
                    target = target + CCPoint{ stepX * k, stepY * k };
                    break;
                }
                this->moveObject(obj, target - pos);
                m_fields->created.push_back(obj);
            }
        }
        this->deselectAll();
        this->selectObjects(source, true);
        notify(fmt::format("Created {} copies", m_fields->created.size()).c_str());
    }

    void onDupLine(CCObject*) { duplicateSelection(0); }
    void onDupCircle(CCObject*) { duplicateSelection(1); }
    void onDupSpiral(CCObject*) { duplicateSelection(2); }
    void onDupGrid(CCObject*) { duplicateSelection(3); }
    void onDupWave(CCObject*) { duplicateSelection(4); }

    void onUndoDup(CCObject*) {
        auto alive = levelObjects();
        this->deselectAll();
        for (auto& obj : m_fields->created) {
            if (alive.count(obj.data())) m_editorLayer->removeObject(obj, false);
        }
        m_fields->created.clear();
    }

    std::vector<GameObject*> beginEdit(size_t minCount) {
        auto objects = selection();
        if (objects.size() < minCount) {
            notify(minCount > 1
                ? fmt::format("Select at least {} objects", minCount).c_str()
                : "Select objects first");
            return {};
        }
        startUndo();
        for (auto obj : objects) m_fields->undo.push_back(snapshot(obj));
        return objects;
    }

    void shiftObject(GameObject * obj, CCPoint delta) {
        if (std::abs(delta.x) > 0.01f || std::abs(delta.y) > 0.01f) this->moveObject(obj, delta);
    }

    void onAlign(CCObject * sender) {
        int mode = static_cast<CCNode*>(sender)->getTag();
        bool distribute = mode >= 6;
        auto objects = beginEdit(distribute ? 3 : 2);
        if (objects.empty()) return;

        bool useY = distribute ? mode == 7 : (mode == 2 || mode == 3 || mode == 5);
        auto coord = [useY](GameObject* o) {
            auto p = o->getPosition();
            return useY ? p.y : p.x;
            };
        float lo = coord(objects[0]), hi = lo;
        for (auto o : objects) {
            lo = std::min(lo, coord(o));
            hi = std::max(hi, coord(o));
        }
        auto moveTo = [&](GameObject* o, float target) {
            float d = target - coord(o);
            shiftObject(o, useY ? CCPoint(0.f, d) : CCPoint(d, 0.f));
            };

        if (distribute) {
            std::sort(objects.begin(), objects.end(),
                [&](GameObject* a, GameObject* b) { return coord(a) < coord(b); });
            float last = static_cast<float>(objects.size() - 1);
            for (size_t i = 0; i < objects.size(); i++) {
                moveTo(objects[i], lo + (hi - lo) * static_cast<float>(i) / last);
            }
        }
        else {
            float target = (mode == 0 || mode == 3) ? lo : (mode == 1 || mode == 2) ? hi : (lo + hi) / 2.f;
            for (auto o : objects) moveTo(o, target);
        }
    }

    void setRowText(CCMenuItemSpriteExtra * item, std::string const& text) {
        static_cast<CCLabelBMFont*>(rowImage(item)->getChildByTag(LABEL))->setString(text.c_str());
    }

    void updateGradientLabels() {
        for (int k = 0; k < 4; k++) {
            if (k < 2) setLit(m_fields->gradTargets[k], k == m_fields->gradTarget);
            setLit(m_fields->gradOrders[k], k == m_fields->gradOrder);
        }
    }

    void onGradientList(CCObject * sender) {
        int index = static_cast<CCNode*>(sender)->getTag();
        bool open = !m_fields->gradSub[index]->isVisible();
        switchSub(m_fields->gradSub, open ? index : -1, 2);
        setLit(m_fields->gradTargetRow, open && index == 0);
        setLit(m_fields->gradOrderRow, open && index == 1);
    }

    void onGradientTarget(CCObject * sender) {
        m_fields->gradTarget = static_cast<CCNode*>(sender)->getTag();
        Mod::get()->setSavedValue<int>("gradient-target", m_fields->gradTarget);
        updateGradientLabels();
    }

    void onGradientOrder(CCObject * sender) {
        m_fields->gradOrder = static_cast<CCNode*>(sender)->getTag();
        Mod::get()->setSavedValue<int>("gradient-order", m_fields->gradOrder);
        updateGradientLabels();
    }

    void onGradient(CCObject*) {
        auto objects = beginEdit(2);
        if (objects.empty()) return;

        // 0 = left to right, 1 = right to left, 2 = bottom to top, 3 = top to bottom
        bool byY = m_fields->gradOrder >= 2;
        bool backwards = m_fields->gradOrder % 2 == 1;
        std::sort(objects.begin(), objects.end(), [byY](GameObject* a, GameObject* b) {
            auto p = a->getPosition(), q = b->getPosition();
            if (byY) return p.y != q.y ? p.y < q.y : p.x < q.x;
            return p.x != q.x ? p.x < q.x : p.y < q.y;
            });
        if (backwards) std::reverse(objects.begin(), objects.end());

        float from = readSigned(m_fields->gradStart);
        float to = readSigned(m_fields->gradEnd);
        float last = static_cast<float>(objects.size() - 1);
        for (size_t i = 0; i < objects.size(); i++) {
            float value = from + (to - from) * static_cast<float>(i) / last;
            auto obj = objects[i];
            switch (m_fields->gradTarget) {
            case 0:
                obj->setRotation(value);
                break;
            case 1: {
                float scale = std::max(0.1f, value);
                obj->updateCustomScaleX(scale);
                obj->updateCustomScaleY(scale);
                break;
            }
            }
        }
    }

    void updateLayerLabels() {
        setRowText(m_fields->layerFromRow, fmt::format("Layer From: {}", Z_LAYER_NAMES[m_fields->layerFrom]));
        setRowText(m_fields->layerToRow, fmt::format("Layer To: {}", Z_LAYER_NAMES[m_fields->layerTo]));
    }

    void onLayerFrom(CCObject*) {
        m_fields->layerFrom = (m_fields->layerFrom + 1) % 10;
        Mod::get()->setSavedValue<int>("z-layer-from", m_fields->layerFrom);
        updateLayerLabels();
    }

    void onLayerTo(CCObject*) {
        m_fields->layerTo = (m_fields->layerTo + 1) % 10;
        Mod::get()->setSavedValue<int>("z-layer-to", m_fields->layerTo);
        updateLayerLabels();
    }

    void onRandomZOrder(CCObject*) {
        auto objects = beginEdit(1);
        if (objects.empty()) return;
        int lo = std::clamp(static_cast<int>(std::lround(readSigned(m_fields->zMin))), -1000, 1000);
        int hi = std::clamp(static_cast<int>(std::lround(readSigned(m_fields->zMax))), -1000, 1000);
        if (lo > hi) std::swap(lo, hi);
        for (auto obj : objects) {
            obj->m_zOrder = std::uniform_int_distribution<int>(lo, hi)(RNG);
        }
    }

    void onRandomZLayer(CCObject*) {
        auto objects = beginEdit(1);
        if (objects.empty()) return;
        int lo = m_fields->layerFrom, hi = m_fields->layerTo;
        if (lo > hi) std::swap(lo, hi);
        for (auto obj : objects) {
            obj->m_zLayer = Z_LAYER_VALUES[std::uniform_int_distribution<int>(lo, hi)(RNG)];
        }
    }

    void onRandomRotation(CCObject*) {
        auto objects = beginEdit(1);
        if (objects.empty()) return;
        float lo = readSigned(m_fields->rotMin), hi = readSigned(m_fields->rotMax);
        if (lo > hi) std::swap(lo, hi);
        float snap = read(m_fields->rotSnap);
        for (auto obj : objects) {
            float value = hi - lo < 0.0001f ? lo : std::uniform_real_distribution<float>(lo, hi)(RNG);
            if (snap > 0.f) value = std::round(value / snap) * snap;
            obj->setRotation(value);
        }
    }

    void onRandomScale(CCObject*) {
        auto objects = beginEdit(1);
        if (objects.empty()) return;
        float lo = std::max(0.1f, read(m_fields->scaleMin)), hi = std::max(0.1f, read(m_fields->scaleMax));
        if (lo > hi) std::swap(lo, hi);
        for (auto obj : objects) {
            float value = hi - lo < 0.0001f ? lo : std::uniform_real_distribution<float>(lo, hi)(RNG);
            obj->updateCustomScaleX(value);
            obj->updateCustomScaleY(value);
        }
    }

    void onSetAxis(CCObject*) {
        auto objects = selection();
        auto win = CCDirector::get()->getWinSize();
        if (objects.empty()) {
            // middle of the visible area: the bottom toolbar covers part of the screen
            auto point = m_editorLayer->m_objectLayer->convertToNodeSpace(
                { win.width / 2, (win.height + m_toolbarHeight) / 2 });
            // snap to half a block so mirrored objects stay on the grid
            m_fields->axis = CCPoint(std::round(point.x / 15.f) * 15.f, std::round(point.y / 15.f) * 15.f);
        }
        else {
            m_fields->axis = objects[0]->getPosition();
        }
        m_fields->hasAxis = true;
    }

    void onMirror(CCObject * sender) {
        if (!m_fields->hasAxis) onSetAxis(nullptr);
        m_fields->mirror = !m_fields->mirror;
        // turning mirror off unlinks the copies, so each can be edited on its own
        if (!m_fields->mirror) {
            syncPairs();
            m_fields->pairs.clear();
        }
        setLit(sender, m_fields->mirror);
        setLit(m_fields->mirrorParent, true);
    }

    CCPoint reflect(CCPoint p, CCPoint axis, bool horizontal) {
        if (horizontal) return { p.x, 2 * axis.y - p.y };
        return { 2 * axis.x - p.x, p.y };
    }

    void syncPairs() {
        auto& pairs = m_fields->pairs;
        if (pairs.empty()) return;
        auto alive = levelObjects();

        for (auto it = pairs.begin(); it != pairs.end();) {
            auto src = it->src.data();
            auto copy = it->copy.data();
            bool hasSrc = alive.count(src);
            bool hasCopy = alive.count(copy);
            if (!hasSrc || !hasCopy) {
                if (!hasSrc && hasCopy) {
                    this->deselectAll();
                    m_editorLayer->removeObject(copy, false);
                }
                it = pairs.erase(it);
                continue;
            }
            copy->setRotation(-src->getRotation());
            copy->setFlipX(it->horizontal ? src->isFlipX() : !src->isFlipX());
            copy->setFlipY(it->horizontal ? !src->isFlipY() : src->isFlipY());
            copy->updateCustomScaleX(src->m_scaleX);
            copy->updateCustomScaleY(src->m_scaleY);
            auto delta = reflect(src->getPosition(), it->axis, it->horizontal) - copy->getPosition();
            if (std::abs(delta.x) > 0.01f || std::abs(delta.y) > 0.01f) {
                this->moveObject(copy, delta);
            }
            ++it;
        }
    }

    void tick(float) {
        auto draw = m_fields->draw;
        draw->clear();
        m_fields->info->setString("");

        m_fields->panel->setVisible(!m_fields->hidden && m_editorLayer->m_playbackMode != PlaybackMode::Playing);
        if (m_editorLayer->m_playbackMode != PlaybackMode::Not) return;

        syncPairs();

        if (m_fields->mirror) {
            auto a = m_fields->axis;
            CCPoint from = m_fields->horizontal ? ccp(0, a.y) : ccp(a.x, 0);
            CCPoint to = m_fields->horizontal ? ccp(100000, a.y) : ccp(a.x, 3000);
            draw->drawSegment(from, to, 0.6f, { 0.f, 1.f, 1.f, 0.8f });
        }

        if (m_fields->ruler) {
            auto objects = selection();
            if (objects.size() != 2) {
                m_fields->info->setString("Select 2 objects");
                return;
            }
            auto a = objects[0]->getPosition();
            auto b = objects[1]->getPosition();
            float dx = std::abs(b.x - a.x);
            float dy = std::abs(b.y - a.y);
            draw->drawSegment(a, b, 0.8f, { 1.f, 1.f, 0.f, 1.f });
            float time = dx / SPEEDS[m_fields->speed];
            m_fields->info->setString(fmt::format(
                "{:.2f} blocks (x {:.2f}, y {:.2f})\n{:.2f}s | {:.1f} frames (60 fps) | {:.0f} ticks (240 tps) at {}",
                ccpDistance(a, b) / 30.f, dx / 30.f, dy / 30.f,
                time, time * 60.f, time * 240.f, SPEED_NAMES[m_fields->speed]
            ).c_str());
        }
    }
};

class $modify(MirrorEditor, LevelEditorLayer) {
    GameObject* createObject(int key, CCPoint position, bool noUndo) {
        auto obj = LevelEditorLayer::createObject(key, position, noUndo);
        auto ui = static_cast<ToolsUI*>(m_editorUI);
        if (obj && ui && ui->m_fields->mirror) {
            auto axis = ui->m_fields->axis;
            bool horizontal = ui->m_fields->horizontal;
            auto copy = LevelEditorLayer::createObject(
                key, ui->reflect(position, axis, horizontal), noUndo);
            if (copy) ui->m_fields->pairs.push_back({ obj, copy, axis, horizontal });
        }
        return obj;
    }
};

$execute{
    listenForKeybindSettingPresses("toggle-menu", [](Keybind const&, bool down, bool repeat, double) {
        if (!down || repeat) return;
        auto ui = EditorUI::get();
        if (!ui) return;
        static_cast<ToolsUI*>(ui)->onKeybind();
    });
    listenForKeybindSettingPresses("toggle-ruler", [](Keybind const&, bool down, bool repeat, double) {
        if (!down || repeat) return;
        if (auto ui = EditorUI::get()) static_cast<ToolsUI*>(ui)->keyRuler();
    });
    listenForKeybindSettingPresses("toggle-mirror", [](Keybind const&, bool down, bool repeat, double) {
        if (!down || repeat) return;
        if (auto ui = EditorUI::get()) static_cast<ToolsUI*>(ui)->keyMirror();
    });
    listenForKeybindSettingPresses("run-scatter", [](Keybind const&, bool down, bool repeat, double) {
        if (!down || repeat) return;
        if (auto ui = EditorUI::get()) static_cast<ToolsUI*>(ui)->keyScatter();
    });
    listenForKeybindSettingPresses("undo-last", [](Keybind const&, bool down, bool repeat, double) {
        if (!down || repeat) return;
        if (auto ui = EditorUI::get()) static_cast<ToolsUI*>(ui)->keyUndo();
    });
    listenForKeybindSettingPresses("duplicate-last", [](Keybind const&, bool down, bool repeat, double) {
        if (!down || repeat) return;
        if (auto ui = EditorUI::get()) static_cast<ToolsUI*>(ui)->keyDuplicate();
    });
    listenForKeybindSettingPresses("apply-gradient", [](Keybind const&, bool down, bool repeat, double) {
        if (!down || repeat) return;
        if (auto ui = EditorUI::get()) static_cast<ToolsUI*>(ui)->keyGradient();
    });
}