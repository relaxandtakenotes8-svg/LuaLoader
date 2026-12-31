#include <Geode/Geode.hpp>
#include <Geode/modify/PlayLayer.hpp>
#include <Geode/modify/PauseLayer.hpp>
extern "C" {
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>
}
using namespace geode::prelude;

static std::vector<lua_State*> scripts;
static CCLabelBMFont* label = nullptr;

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
// corta bucles infinitos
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
        lua_setglobal(L, name); // no repetir el mismo error cada frame
    }
}
static void unload() {
    for (auto L : scripts) lua_close(L);
    scripts.clear();
    CCDirector::get()->getScheduler()->setTimeScale(1.f);
}
static void load() {
    unload();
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
            {"jump", l_jump}, {"x", l_x}, {"y", l_y},
            {"speed", l_speed}, {"text", l_text}, {nullptr, nullptr}
        };
        luaL_newlib(L, api);
        lua_setglobal(L, "gd");
        lua_sethook(L, stop, LUA_MASKCOUNT, 1000000);
        if (luaL_dostring(L, code.unwrap().c_str()) != LUA_OK) { report(L); lua_close(L); continue; }
        scripts.push_back(L);
    }
}

class $modify(PlayLayer) {
    bool init(GJGameLevel* level, bool a, bool b) {
        if (!PlayLayer::init(level, a, b)) return false;
        label = CCLabelBMFont::create("", "bigFont.fnt");
        label->setScale(0.4f);
        label->setPosition({CCDirector::get()->getWinSize().width / 2, 30.f});
        this->addChild(label, 1000);
        load();
        for (auto L : scripts) call(L, "on_start");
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
        auto btn = CCMenuItemExt::createSpriteExtra(ButtonSprite::create("Pegar Lua"), [](auto) {
            auto code = utils::clipboard::read();
            auto ok = !code.empty() && file::writeString(Mod::get()->getConfigDir() / "pegado.lua", code).isOk();
            if (ok) load();
            Notification::create(ok ? "Script cargado" : "No se pudo pegar")->show();
        });
        menu->addChild(btn);
        menu->setPosition({70.f, 25.f});
        this->addChild(menu, 100);
    }
};
