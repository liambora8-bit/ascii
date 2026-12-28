#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>

#include <cmath>
#include <set>
#include <string>
#include <utility>

using namespace geode::prelude;

namespace {
    // Vanilla object IDs used to decorate
    constexpr int FILL_ID = 211;     // colored inner square
    constexpr int LINE_ID = 468;     // thin line, drawn along one edge
    constexpr int GLOW_ID = 1011;    // 30x30 gradient

    using Cell = std::pair<int, int>;

    // Reads a key from an object save string ("1,8,2,15,3,15,...")
    float readKey(std::string const& data, std::string const& key, float fallback) {
        size_t pos = 0;
        while (pos < data.size()) {
            auto keyEnd = data.find(',', pos);
            if (keyEnd == std::string::npos) break;
            auto valueEnd = data.find(',', keyEnd + 1);
            if (valueEnd == std::string::npos) valueEnd = data.size();
            if (data.compare(pos, keyEnd - pos, key) == 0) {
                return utils::numFromString<float>(data.substr(keyEnd + 1, valueEnd - keyEnd - 1))
                    .unwrapOr(fallback);
            }
            pos = valueEnd + 1;
        }
        return fallback;
    }

    Cell toCell(float x, float y) {
        return { static_cast<int>(std::floor(x / 30.f)), static_cast<int>(std::floor(y / 30.f)) };
    }

    // Only normal full-size blocks are handled (no slopes, slabs or scaled blocks)
    bool isFullBlock(GameObject* obj) {
        if (obj->m_objectType != GameObjectType::Solid) return false;
        auto const& rect = obj->getObjectRect();
        return std::abs(rect.size.width - 30.f) < 1.f && std::abs(rect.size.height - 30.f) < 1.f;
    }
}

class $modify(AutoDecoUI, EditorUI) {
    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;

        auto button = CCMenuItemSpriteExtra::create(
            ButtonSprite::create("Deco"), this, menu_selector(AutoDecoUI::onDecorate)
        );
        button->setID("decorate-button"_spr);

        auto menu = CCMenu::create();
        menu->setID("decorate-menu"_spr);
        auto winSize = CCDirector::get()->getWinSize();
        menu->setPosition({ winSize.width / 2.f, winSize.height - 48.f });
        button->setScale(0.6f);
        button->m_baseScale = 0.6f;
        menu->addChild(button);
        this->addChild(menu, 10);

        return true;
    }

    void onDecorate(CCObject*) {
        if (m_editorLayer->m_playbackMode != PlaybackMode::Not) return;

        auto selected = this->getSelectedObjects();
        if (!selected || selected->count() == 0) {
            Notification::create("Select some blocks first", NotificationIcon::Warning)->show();
            return;
        }

        auto mod = Mod::get();
        bool const fill = mod->getSettingValue<bool>("fill");
        bool const outline = mod->getSettingValue<bool>("outline");
        bool const glow = mod->getSettingValue<bool>("glow");
        int const fillColor = mod->getSettingValue<int64_t>("fill-color");
        int const outlineColor = mod->getSettingValue<int64_t>("outline-color");
        int const glowColor = mod->getSettingValue<int64_t>("glow-color");
        int const layer = mod->getSettingValue<int64_t>("deco-layer");

        // Every block in the level counts as a neighbour, not just selected ones
        std::set<Cell> solid;
        std::set<Cell> done;
        for (auto obj : CCArrayExt<GameObject*>(m_editorLayer->m_objects)) {
            bool const block = isFullBlock(obj);
            bool const deco = obj->m_objectID == FILL_ID || obj->m_objectID == LINE_ID;
            if (!block && !deco) continue;

            std::string data = obj->getSaveString(m_editorLayer);
            auto cell = toCell(readKey(data, "2", 0.f), readKey(data, "3", 0.f));
            if (block) solid.insert(cell);
            else if (static_cast<int>(readKey(data, "20", 0.f)) == layer) done.insert(cell);
        }

        std::string out;
        auto add = [&](int id, float x, float y, int rotation, int color, int zLayer, int zOrder) {
            out += fmt::format(
                "1,{},2,{},3,{},6,{},20,{},21,{},22,{},24,{},25,{};",
                id, x, y, rotation, layer, color, color, zLayer, zOrder
            );
        };

        int count = 0;
        for (auto obj : CCArrayExt<GameObject*>(selected)) {
            if (!isFullBlock(obj)) continue;

            std::string data = obj->getSaveString(m_editorLayer);
            float const x = readKey(data, "2", 0.f);
            float const y = readKey(data, "3", 0.f);
            auto const cell = toCell(x, y);
            // Skip blocks that already have deco on this layer
            if (!done.insert(cell).second) continue;
            count++;

            if (fill) add(FILL_ID, x, y, 0, fillColor, 5, 10);

            // Up, right, down, left. Rotation is clockwise.
            struct Side { int dx, dy, rotation; };
            for (auto side : { Side{0, 1, 0}, Side{1, 0, 90}, Side{0, -1, 180}, Side{-1, 0, 270} }) {
                if (solid.contains({ cell.first + side.dx, cell.second + side.dy })) continue;
                if (outline) {
                    add(LINE_ID, x + side.dx * 14.25f, y + side.dy * 14.25f,
                        side.rotation, outlineColor, 5, 11);
                }
                if (glow) {
                    add(GLOW_ID, x + side.dx * 30.f, y + side.dy * 30.f,
                        side.rotation, glowColor, 3, 1);
                }
            }
        }

        if (out.empty()) {
            Notification::create("No undecorated full blocks selected", NotificationIcon::Warning)->show();
            return;
        }

        auto created = m_editorLayer->createObjectsFromString(out, true, false);
        if (!created || created->count() == 0) {
            Notification::create("Could not add deco (object limit?)", NotificationIcon::Error)->show();
            return;
        }
        // One undo step removes the whole batch
        m_editorLayer->addToUndoList(UndoObject::createWithArray(created, UndoCommand::Paste), false);
        this->updateButtons();

        Notification::create(
            fmt::format("Decorated {} blocks", count), NotificationIcon::Success
        )->show();
    }
};
