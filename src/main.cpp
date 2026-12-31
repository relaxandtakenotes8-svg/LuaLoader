#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
#include <Geode/modify/GJBaseGameLayer.hpp>
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}
using namespace geode::prelude;

static std::vector<lua_State*> scripts;
static CCLabelBMFont* label = nullptr;
static bool holding = false;

static int l_pressed(lua_State* L) {
    lua_pushboolean(L, holding);
    return 1;
}
static int l_jump(lua_State* L) {
    if (auto pl = PlayLayer::get()) pl->handleButton(lua_toboolean(L, 1), 1, true);
    return 0;
}
static int l_x(lua_State* L) {
    auto pl = PlayLayer::get();
    lua_pushnumber(L, pl ? pl->m_player1->getPositionX() : 0);
    return 1;
}
static int l_y(lua_State* L) {
    auto pl = PlayLayer::get();
    lua_pushnumber(L, pl ? pl->m_player1->getPositionY() : 0);
    return 1;
}
static int l_speed(lua_State* L) {
    float s = std::clamp((float)luaL_checknumber(L, 1), 0.1f, 4.f);
    CCDirector::get()->getScheduler()->setTimeScale(s);
    return 0;
}
static int l_text(lua_State* L) {
    auto s = luaL_checkstring(L, 1);
    if (label) label->setString(s);
    return 0;
}
static void stop(lua_State* L, lua_Debug*) { luaL_error(L, "el script tarda demasiado"); }

static void report(lua_State* L) {
    auto msg = lua_tostring(L, -1);
    std::string err = msg ? msg : "error";
    log::error("{}", err);
    Notification::create(err, NotificationIcon::Error)->show();
    lua_pop(L, 1);
}
static void call(lua_State* L, const char* name, float arg = 0.f) {
    lua_getglobal(L, name);
    if (!lua_isfunction(L, -1)) { lua_pop(L, 1); return; }
    lua_pushnumber(L, arg);
    lua_sethook(L, stop, LUA_MASKCOUNT, 1000000);
    if (lua_pcall(L, 1, 0, 0) != LUA_OK) {
        report(L);
        lua_pushnil(L);
        lua_setglobal(L, name);
    }
}
static void unload() {
    for (auto L : scripts) lua_close(L);
    scripts.clear();
    CCDirector::get()->getScheduler()->setTimeScale(1.f);
    if (label) label->setString("");
}
static void load() {
    unload();
    std::error_code old;
    std::filesystem::remove((Mod::get()->getConfigDir() / "pegado.lua").toStdPath(), old);
    auto files = file::readDirectory(Mod::get()->getConfigDir());
    if (!files) return;
    for (auto const& path : files.unwrap()) {
        if (path.extension() != ".lua") continue;
        auto code = file::readString(path);
        if (!code) continue;
        auto L = luaL_newstate();
        luaL_requiref(L, "_G", luaopen_base, 1);
        luaL_requiref(L, "math", luaopen_math, 1);
        luaL_requiref(L, "string", luaopen_string, 1);
        luaL_requiref(L, "table", luaopen_table, 1);
        lua_settop(L, 0);
        for (auto n : {"dofile", "loadfile", "load"}) { lua_pushnil(L); lua_setglobal(L, n); }
        static const luaL_Reg api[] = {
            {"jump", l_jump}, {"x", l_x}, {"y", l_y}, {"pressed", l_pressed},
            {"speed", l_speed}, {"text", l_text}, {nullptr, nullptr}
        };
        luaL_newlib(L, api);
        lua_setglobal(L, "gd");
        lua_sethook(L, stop, LUA_MASKCOUNT, 1000000);
        if (luaL_dostring(L, code.unwrap().c_str()) != LUA_OK) { report(L); lua_close(L); continue; }
        scripts.push_back(L);
    }
}
static void reload() {
    load();
    for (auto L : scripts) call(L, "on_start");
}
static auto scriptPath(int i) {
    return Mod::get()->getConfigDir() / fmt::format("script{}.lua", i);
}
static bool hasScript(int i) {
    std::error_code ec;
    return std::filesystem::exists(scriptPath(i).toStdPath(), ec);
}

class ScriptMenu : public geode::Popup {
    std::string m_code;
    CCLabelBMFont* m_box = nullptr;
    std::vector<CCNode*> m_rows;

    CCLabelBMFont* text(char const* s, float x, float y) {
        auto l = CCLabelBMFont::create(s, "bigFont.fnt");
        l->setScale(0.4f);
        l->setPosition({x, y});
        m_mainLayer->addChild(l);
        return l;
    }
    CCNode* button(char const* s, float x, float y, std::function<void()> fn) {
        auto sprite = ButtonSprite::create(s);
        sprite->setScale(0.6f);
        auto b = CCMenuItemExt::createSpriteExtra(sprite, [fn](auto) { fn(); });
        b->setPosition({x, y});
        m_buttonMenu->addChild(b);
        return b;
    }
    void refresh() {
        for (auto n : m_rows) n->removeFromParent();
        m_rows.clear();
        float y = 140.f;
        for (int i = 1; i <= 5; i++) {
            if (!hasScript(i)) continue;
            m_rows.push_back(text(fmt::format("Script {}", i).c_str(), 110.f, y));
            m_rows.push_back(button("X", 240.f, y, [this, i] {
                std::error_code ec;
                std::filesystem::remove(scriptPath(i).toStdPath(), ec);
                reload();
                later();
            }));
            y -= 28.f;
        }
    }
    void later() {
        queueInMainThread([self = Ref(this)] { self->refresh(); });
    }
    void add() {
        if (m_code.empty()) {
            Notification::create("Primero toca Pegar")->show();
            return;
        }
        for (int i = 1; i <= 5; i++) {
            if (hasScript(i)) continue;
            if (!file::writeString(scriptPath(i), m_code).isOk()) return;
            m_code.clear();
            m_box->setString("(caja vacia)");
            reload();
            later();
            return;
        }
        Notification::create("Borra uno primero")->show();
    }
    bool init() {
        if (!Popup::init(300.f, 240.f)) return false;
        this->setTitle("Mis Scripts");
        m_box = text("(caja vacia)", 110.f, 190.f);
        button("Pegar", 100.f, 168.f, [this] {
            m_code = utils::clipboard::read();
            auto line = m_code.substr(0, m_code.find('\n'));
            m_box->setString(m_code.empty() ? "(caja vacia)" : line.c_str());
            m_box->limitLabelWidth(180.f, 0.4f, 0.2f);
        });
        button("+", 240.f, 190.f, [this] { add(); });
        refresh();
        return true;
    }
public:
    static ScriptMenu* create() {
        auto p = new ScriptMenu();
        if (p->init()) {
            p->autorelease();
            return p;
        }
        delete p;
        return nullptr;
    }
};

class $modify(GJBaseGameLayer) {
    void handleButton(bool down, int button, bool isPlayer1) {
        if (button == 1 && isPlayer1) holding = down;
        GJBaseGameLayer::handleButton(down, button, isPlayer1);
    }
};

class $modify(PlayLayer) {
    bool init(GJGameLevel* level, bool a) {
        if (!PlayLayer::init(level, a)) return false;
        label = CCLabelBMFont::create("", "bigFont.fnt");
        label->setScale(0.4f);
        label->setPosition({CCDirector::get()->getWinSize().width / 2, 30.f});
        this->addChild(label, 1000);
        holding = false;
        reload();
        return true;
    }
    void postUpdate(float dt) {
        PlayLayer::postUpdate(dt);
        for (auto L : scripts) call(L, "on_update", dt);
    }
    void resetLevel() {
        PlayLayer::resetLevel();
        for (auto L : scripts) call(L, "on_reset");
    }
    void onQuit() {
        unload();
        label = nullptr;
        PlayLayer::onQuit();
    }
};

class $modify(PauseLayer) {
    void customSetup() {
        PauseLayer::customSetup();
        auto menu = CCMenu::create();
        auto btn = CCMenuItemExt::createSpriteExtra(ButtonSprite::create("Mis Scripts"), [](auto) {
            ScriptMenu::create()->show();
        });
        menu->addChild(btn);
        menu->setPosition({80.f, 25.f});
        this->addChild(menu, 100);
    }
};
