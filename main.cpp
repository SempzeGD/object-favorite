#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/utils/Keyboard.hpp>
#include <alphalaneous.editortab_api/API.hpp>

using namespace geode::prelude;
namespace et = alpha::editor_tabs;

static std::vector<int> loadFavorites() {
    return Mod::get()->getSavedValue<std::vector<int>>("favorites");
}

static void saveFavorites(std::vector<int> const& ids) {
    Mod::get()->setSavedValue("favorites", ids);
}

static bool isUnderMouse(CCNode* node) {
    if (!node->getParent() || !nodeIsVisible(node)) return false;
    CCRect rect{ { 0.f, 0.f }, node->getContentSize() };
    return rect.containsPoint(node->convertToNodeSpace(getMousePos()));
}

class $modify(FavoritesEditorUI, EditorUI) {
    struct Fields {
        Ref<et::EditorTab> m_tab;
    };

    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;

        auto mode = et::getMode(et::Build);
        if (!mode) return true;

        auto items = CCArray::create();
        for (int id : loadFavorites()) {
            items->addObject(this->createFavoriteButton(id));
        }

        m_fields->m_tab = et::EditorTab::create(items, 14, true);
        mode->createTab(
            "favorites"_spr, m_fields->m_tab,
            CCSprite::createWithSpriteFrameName("GJ_starsIcon_001.png")
        );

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

    CreateMenuItem* createFavoriteButton(int id) {
        // use the same button background as the original block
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

    bool handleRightClick() {
        // only in build mode, with no menu or popup open
        if (m_selectedMode != 2 || !nodeIsVisible(this)) return false;
        if (m_editorLayer->getChildByType<EditorPauseLayer>(0)) return false;
        auto scene = CCScene::get();
        if (scene->getChildByType<EditorPauseLayer>(0)) return false;
        if (scene->getChildByType<FLAlertLayer>(0)) return false;

        auto tab = m_fields->m_tab;

        // right click inside the favorites tab: remove
        for (auto item : CCArrayExt<CreateMenuItem*>(tab->getItems())) {
            if (!isUnderMouse(item)) continue;

            auto favorites = loadFavorites();
            std::erase(favorites, item->m_objectID);
            saveFavorites(favorites);

            Ref<CreateMenuItem> keep = item;
            tab->removeItem(item);
            m_createButtonArray->removeObject(item);
            return true;
        }

        // right click anywhere else in the object bar: add
        for (auto item : CCArrayExt<CreateMenuItem*>(m_createButtonArray)) {
            if (!isUnderMouse(item)) continue;

            int id = item->m_objectID;
            if (id <= 0) return false; // custom objects are not supported

            auto favorites = loadFavorites();
            if (std::find(favorites.begin(), favorites.end(), id) == favorites.end()) {
                favorites.push_back(id);
                saveFavorites(favorites);
                tab->addItem(this->createFavoriteButton(id));
                this->updateCreateMenu(false);
                Notification::create("Added to favorites", NotificationIcon::Success)->show();
            }
            return true;
        }

        return false;
    }
};
