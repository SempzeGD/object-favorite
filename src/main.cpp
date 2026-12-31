#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/utils/Keyboard.hpp>
#include <Geode/ui/TextInput.hpp>
#include <alphalaneous.editortab_api/API.hpp>

using namespace geode::prelude;
namespace et = alpha::editor_tabs;

struct Favorite {
    int id = 0;
    std::string data; // saved object properties, empty = plain block
    int base = -1;    // preview colors as 0xRRGGBB, -1 = none
    int detail = -1;
};

struct Category {
    std::string name;
    std::vector<Favorite> items;
};

static std::vector<Category> loadCategories() {
    std::vector<Category> result;
    auto saved = Mod::get()->getSavedValue<matjson::Value>("categories");
    for (auto const& entry : saved) {
        Category category{ entry["name"].asString().unwrapOr("?"), {} };
        for (auto const& item : entry["items"]) {
            category.items.push_back({
                static_cast<int>(item["id"].asInt().unwrapOr(0)),
                item["data"].asString().unwrapOr(""),
                static_cast<int>(item["base"].asInt().unwrapOr(-1)),
                static_cast<int>(item["detail"].asInt().unwrapOr(-1))
            });
        }
        result.push_back(category);
    }
    if (result.empty()) {
        // first run: keep favorites from the old version
        Category main{ "Main", {} };
        for (int id : Mod::get()->getSavedValue<std::vector<int>>("favorites")) {
            main.items.push_back({ id, "" });
        }
        result.push_back(main);
    }
    return result;
}

static void saveCategories(std::vector<Category> const& categories) {
    auto array = matjson::Value::array();
    for (auto const& category : categories) {
        auto items = matjson::Value::array();
        for (auto const& item : category.items) {
            items.push(matjson::makeObject({
                { "id", item.id }, { "data", item.data },
                { "base", item.base }, { "detail", item.detail }
            }));
        }
        array.push(matjson::makeObject({ { "name", category.name }, { "items", items } }));
    }
    Mod::get()->setSavedValue("categories", array);
}

// removes position (and groups unless wanted) from an object save string
static std::string cleanSaveString(std::string save, bool keepGroups) {
    if (!save.empty() && save.back() == ';') save.pop_back();
    auto parts = string::split(save, ",");
    std::string result;
    for (size_t i = 0; i + 1 < parts.size(); i += 2) {
        auto const& key = parts[i];
        // position, editor layers and linked group are never saved
        if (key == "2" || key == "3" || key == "20" || key == "61" || key == "108") continue;
        if (!keepGroups && (key == "33" || key == "57")) continue;
        if (!result.empty()) result += ",";
        result += key + "," + parts[i + 1];
    }
    return result;
}

static ccColor3B unpack(int color, float factor) {
    return {
        static_cast<GLubyte>(((color >> 16) & 255) * factor),
        static_cast<GLubyte>(((color >> 8) & 255) * factor),
        static_cast<GLubyte>((color & 255) * factor)
    };
}

static GameObject* findPreview(CCNode* node) {
    for (auto child : node->getChildrenExt<CCNode>()) {
        if (auto object = typeinfo_cast<GameObject*>(child)) return object;
        if (auto object = findPreview(child)) return object;
    }
    return nullptr;
}

static std::string channelName(int id) {
    switch (id) {
        case 1000: return "BG";
        case 1001: return "G1";
        case 1002: return "Line";
        case 1003: return "3DL";
        case 1004: return "Obj";
        case 1005: return "P1";
        case 1006: return "P2";
        case 1007: return "LBG";
        case 1009: return "G2";
        case 1010: return "Black";
        case 1011: return "White";
        case 1012: return "Lighter";
        default: return std::to_string(id);
    }
}

static std::string describeHSV(std::string const& value) {
    auto parts = string::split(value, "a");
    if (parts.size() < 3) return "-";
    return fmt::format("H {}  S {}  V {}", parts[0], parts[1], parts[2]);
}

static std::string describe(Favorite const& favorite) {
    if (favorite.data.empty()) return fmt::format("ID {}\nNo saved properties", favorite.id);

    std::map<std::string, std::string> values;
    auto parts = string::split(favorite.data, ",");
    for (size_t i = 0; i + 1 < parts.size(); i += 2) values[parts[i]] = parts[i + 1];

    auto channel = [&](char const* key) -> std::string {
        if (!values.contains(key)) return "Default";
        return channelName(utils::numFromString<int>(values[key]).unwrapOr(0));
    };
    auto hsv = [&](char const* flag, char const* key) -> std::string {
        if (values[flag] != "1") return "-";
        return describeHSV(values[key]);
    };
    std::string groups = values["57"].empty() ? "-" : values["57"];
    std::replace(groups.begin(), groups.end(), '.', ' ');

    return fmt::format(
        "ID {}\nColor: {}\nDetail: {}\nColor HSV: {}\nDetail HSV: {}\nGroups: {}",
        favorite.id, channel("21"), channel("22"),
        hsv("41", "43"), hsv("42", "44"), groups
    );
}

static bool isUnderMouse(CCNode* node) {
    if (!node->getParent() || !nodeIsVisible(node)) return false;
    CCRect rect{ { 0.f, 0.f }, node->getContentSize() };
    return rect.containsPoint(node->convertToNodeSpace(getMousePos()));
}

class NamePopup : public geode::Popup {
protected:
    TextInput* m_input = nullptr;
    geode::Function<void(std::string)> m_done;

    bool init(geode::Function<void(std::string)> done) {
        if (!Popup::init(240.f, 140.f)) return false;
        m_done = std::move(done);
        this->setTitle("New category");

        m_input = TextInput::create(190.f, "Name");
        m_input->setMaxCharCount(12);
        m_mainLayer->addChildAtPosition(m_input, Anchor::Center, { 0.f, 5.f });

        auto button = CCMenuItemExt::createSpriteExtra(
            ButtonSprite::create("Create"),
            [this](auto) {
                auto name = m_input->getString();
                if (name.empty()) return;
                m_done(name);
                this->onClose(nullptr);
            }
        );
        m_buttonMenu->addChildAtPosition(button, Anchor::Bottom, { 0.f, 28.f });
        return true;
    }

public:
    static NamePopup* create(geode::Function<void(std::string)> done) {
        auto popup = new NamePopup();
        if (popup->init(std::move(done))) {
            popup->autorelease();
            return popup;
        }
        delete popup;
        return nullptr;
    }
};

class $modify(FavoritesEditorUI, EditorUI) {
    struct Fields {
        Ref<et::EditorTab> m_tab;
        CCMenu* m_bar = nullptr;
        std::vector<Ref<CreateMenuItem>> m_buttons; // same order as the current category
        std::vector<Favorite> m_shown;
        CCNode* m_tooltip = nullptr;
        int m_hovered = -1;
        int m_activeIndex = -1; // which favorite was clicked
        int m_current = 0;
        int m_activeID = 0;
        std::string m_activeData;
    };

    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;

        auto mode = et::getMode(et::Build);
        if (!mode) return true;

        m_fields->m_tab = et::EditorTab::create(CCArray::create(), 14, true);
        mode->createTab(
            "favorites"_spr, m_fields->m_tab,
            CCSprite::createWithSpriteFrameName("GJ_starsIcon_001.png")
        );

        auto bar = CCMenu::create();
        bar->setContentSize({ 360.f, 20.f });
        bar->setAnchorPoint({ .5f, .5f });
        bar->ignoreAnchorPointForPosition(false);
        bar->setPosition({ CCDirector::get()->getWinSize().width / 2.f, 104.f });
        bar->setLayout(RowLayout::create()->setGap(4.f));
        bar->setVisible(false);
        this->addChild(bar, 10);
        m_fields->m_bar = bar;

        this->rebuildFavorites();
        this->schedule(schedule_selector(FavoritesEditorUI::updateBar));

        this->addEventListener(MouseInputEvent(), [this](MouseInputData& data) {
            if (data.button == MouseInputData::Button::Right &&
                data.action == MouseInputData::Action::Press &&
                this->handleRightClick()) {
                return ListenerResult::Stop;
            }
            return ListenerResult::Propagate;
        });

        return true;
    }

    void updateBar(float) {
        bool visible = m_selectedMode == 2 && nodeIsVisible(m_fields->m_tab);
        m_fields->m_bar->setVisible(visible);

        int hovered = -1;
        auto const& buttons = m_fields->m_buttons;
        for (size_t i = 0; i < buttons.size() && i < m_fields->m_shown.size(); i++) {
            auto const& favorite = m_fields->m_shown[i];
            // reapplied every frame: the game darkens every button with the
            // selected ID, but only the clicked favorite should look selected
            bool selected = static_cast<int>(i) == m_fields->m_activeIndex
                && favorite.id == m_selectedObjectIndex;
            GLubyte shade = selected ? 127 : 255;
            if (auto image = typeinfo_cast<ButtonSprite*>(buttons[i]->getNormalImage())) {
                image->setColor({ shade, shade, shade });
            }
            if (favorite.base >= 0) {
                if (auto preview = findPreview(buttons[i])) {
                    float factor = selected ? .5f : 1.f;
                    preview->setColor(unpack(favorite.base, factor));
                    if (preview->m_colorSprite) {
                        preview->m_colorSprite->setColor(unpack(favorite.detail, factor));
                    }
                }
            }
            if (visible && isUnderMouse(buttons[i])) hovered = i;
        }

        if (hovered != m_fields->m_hovered) this->showTooltip(hovered);
    }

    void showTooltip(int index) {
        m_fields->m_hovered = index;
        if (m_fields->m_tooltip) {
            m_fields->m_tooltip->removeFromParent();
            m_fields->m_tooltip = nullptr;
        }
        if (index < 0) return;

        auto label = CCLabelBMFont::create(describe(m_fields->m_shown[index]).c_str(), "chatFont.fnt");
        label->setScale(.6f);
        auto size = label->getScaledContentSize() + CCSize{ 12.f, 10.f };

        auto box = CCLayerColor::create({ 0, 0, 0, 200 }, size.width, size.height);
        label->setPosition(size / 2.f);
        box->addChild(label);

        auto win = CCDirector::get()->getWinSize();
        float x = std::clamp(getMousePos().x - size.width / 2.f, 2.f, win.width - size.width - 2.f);
        box->setPosition({ x, 118.f });
        this->addChild(box, 100);
        m_fields->m_tooltip = box;
    }

    // color of one part of a placed object: its channel plus its HSV
    int objectColor(GameObject* object, GJSpriteColor* sprite) {
        if (!sprite) return 0xffffff;
        int channel = sprite->m_colorID ? sprite->m_colorID : sprite->m_defaultColorID;
        ccColor3B color;
        if (channel == 1010) color = { 0, 0, 0 };
        else if (channel == 1011) color = { 255, 255, 255 };
        else color = m_editorLayer->m_effectManager->activeColorForIndex(channel);
        if (sprite->m_usesHSV) color = GameToolbox::transformColor(color, sprite->m_hsv);
        return (color.r << 16) | (color.g << 8) | color.b;
    }

    void addFavorite(int id, GameObject* object) {
        Favorite favorite{ id };
        if (object) {
            bool keepGroups = CCKeyboardDispatcher::get()->getShiftKeyPressed();
            favorite.data = cleanSaveString(object->getSaveString(m_editorLayer), keepGroups);
            favorite.base = this->objectColor(object, object->m_baseColor);
            favorite.detail = object->m_detailColor
                ? this->objectColor(object, object->m_detailColor)
                : favorite.base;
        }

        auto categories = loadCategories();
        auto& items = categories[m_fields->m_current].items;
        bool exists = std::any_of(items.begin(), items.end(), [&](Favorite const& other) {
            return other.id == favorite.id && other.data == favorite.data;
        });
        if (exists) return;

        items.push_back(favorite);
        saveCategories(categories);
        this->rebuildFavorites();
        Notification::create(
            object ? "Added with properties" : "Added to favorites",
            NotificationIcon::Success
        )->show();
    }

    CCMenuItemSpriteExtra* createBarButton(
        std::string const& text, char const* texture, geode::Function<void(CCMenuItemSpriteExtra*)> callback
    ) {
        auto sprite = ButtonSprite::create(text.c_str(), "bigFont.fnt", texture, .8f);
        sprite->setScale(.5f);
        return CCMenuItemExt::createSpriteExtra(sprite, std::move(callback));
    }

    void rebuildFavorites() {
        auto categories = loadCategories();
        auto& current = m_fields->m_current;
        current = std::clamp(current, 0, static_cast<int>(categories.size()) - 1);

        for (auto const& button : m_fields->m_buttons) {
            m_fields->m_tab->removeItem(button);
            m_createButtonArray->removeObject(button);
        }
        m_fields->m_buttons.clear();
        m_fields->m_activeData.clear();
        m_fields->m_activeIndex = -1;
        m_fields->m_shown = categories[current].items;
        this->showTooltip(-1);

        for (auto const& favorite : categories[current].items) {
            auto button = this->createFavoriteButton(favorite.id);
            m_fields->m_buttons.push_back(button);
            m_fields->m_tab->addItem(button);
        }

        auto bar = m_fields->m_bar;
        bar->removeAllChildren();
        for (int i = 0; i < static_cast<int>(categories.size()); i++) {
            auto texture = i == current ? "GJ_button_02.png" : "GJ_button_04.png";
            auto button = this->createBarButton(categories[i].name, texture, [this, i](auto) {
                m_fields->m_current = i;
                // rebuild next frame, because it deletes the button being clicked
                queueInMainThread([self = Ref(this)] { self->rebuildFavorites(); });
            });
            button->setTag(i);
            bar->addChild(button);
        }
        if (categories.size() < 8) {
            auto plus = this->createBarButton("+", "GJ_button_01.png", [this](auto) {
                NamePopup::create([self = Ref(this)](std::string name) {
                    auto categories = loadCategories();
                    categories.push_back({ name, {} });
                    saveCategories(categories);
                    self->m_fields->m_current = categories.size() - 1;
                    self->rebuildFavorites();
                })->show();
            });
            plus->setTag(-1);
            bar->addChild(plus);
        }
        bar->updateLayout();
        this->updateCreateMenu(false);
    }

    CreateMenuItem* createFavoriteButton(int id) {
        int background = 4;
        for (auto const& tab : et::getAllCreateObjects()) {
            for (auto const& item : tab) {
                if (item.id == id) background = item.background;
            }
        }
        auto button = this->getCreateBtn(id, background);
        if (!m_createButtonArray->containsObject(button)) {
            m_createButtonArray->addObject(button);
        }
        return button;
    }

    void confirmDelete(int index) {
        createQuickPopup(
            "Delete category", "Delete this category and its favorites?",
            "Cancel", "Delete",
            [self = Ref(this), index](auto, bool confirmed) {
                if (!confirmed) return;
                auto categories = loadCategories();
                if (categories.size() < 2 || index >= static_cast<int>(categories.size())) return;
                categories.erase(categories.begin() + index);
                saveCategories(categories);
                self->m_fields->m_current = 0;
                self->rebuildFavorites();
            }
        );
    }

    bool handleRightClick() {
        if (m_selectedMode != 2 || !nodeIsVisible(this)) return false;
        if (m_editorLayer->getChildByType<EditorPauseLayer>(0)) return false;
        auto scene = CCScene::get();
        if (scene->getChildByType<EditorPauseLayer>(0)) return false;
        if (scene->getChildByType<FLAlertLayer>(0)) return false;

        // right click a category: delete it
        for (auto button : m_fields->m_bar->getChildrenExt<CCNode>()) {
            if (button->getTag() < 0 || !isUnderMouse(button)) continue;
            this->confirmDelete(button->getTag());
            return true;
        }

        auto categories = loadCategories();
        auto& items = categories[m_fields->m_current].items;

        // right click a favorite: remove it
        for (size_t i = 0; i < m_fields->m_buttons.size() && i < items.size(); i++) {
            if (!isUnderMouse(m_fields->m_buttons[i])) continue;
            items.erase(items.begin() + i);
            saveCategories(categories);
            this->rebuildFavorites();
            return true;
        }

        // right click a block in the object bar
        for (auto button : CCArrayExt<CreateMenuItem*>(m_createButtonArray)) {
            if (!isUnderMouse(button)) continue;

            int id = button->m_objectID;
            if (id <= 0) return false; // custom objects are not supported

            // if one object of the same type is selected, save its properties
            GameObject* object = nullptr;
            auto selected = this->getSelectedObjects();
            if (selected && selected->count() == 1) {
                auto first = static_cast<GameObject*>(selected->objectAtIndex(0));
                if (first->m_objectID == id) object = first;
            }
            this->addFavorite(id, object);
            return true;
        }

        // right click an object in the level
        auto mouse = getMousePos();
        if (mouse.y <= m_toolbarHeight) return false;
        auto object = m_editorLayer->objectAtPosition(
            m_editorLayer->m_objectLayer->convertToNodeSpace(mouse)
        );
        if (!object || object->m_objectID <= 0) return false;
        this->addFavorite(object->m_objectID, object);
        return true;
    }

    void onCreateButton(CCObject* sender) {
        int previous = m_fields->m_activeIndex;
        int clicked = -1;
        auto const& buttons = m_fields->m_buttons;
        for (size_t i = 0; i < buttons.size() && i < m_fields->m_shown.size(); i++) {
            if (buttons[i].data() == sender) clicked = i;
        }

        m_fields->m_activeIndex = clicked;
        m_fields->m_activeData.clear();
        if (clicked >= 0) {
            auto const& favorite = m_fields->m_shown[clicked];
            m_fields->m_activeID = favorite.id;
            m_fields->m_activeData = favorite.data;
            // switching between two favorites of the same block must not deselect it
            if (clicked != previous && m_selectedObjectIndex == favorite.id) {
                m_selectedObjectIndex = 0;
            }
        }
        EditorUI::onCreateButton(sender);
    }

    GameObject* createObject(int objectID, CCPoint position) {
        if (m_fields->m_activeData.empty() || objectID != m_fields->m_activeID) {
            return EditorUI::createObject(objectID, position);
        }

        // paste the saved object, then move it to where the player clicked
        auto save = fmt::format(
            "{},2,{},3,{};", m_fields->m_activeData, position.x, position.y
        );
        auto pasted = this->pasteObjects(save, false, false);
        if (!pasted || pasted->count() == 0) {
            return EditorUI::createObject(objectID, position);
        }
        auto object = static_cast<GameObject*>(pasted->objectAtIndex(0));
        this->moveObject(object, position - object->getPosition());
        return object;
    }
};
