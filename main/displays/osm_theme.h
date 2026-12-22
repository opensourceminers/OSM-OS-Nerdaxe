#pragma once

#include "images/themes/themes.h"

// Display design of Open Source Miners, used by all boards since 12.12.2026. It has no background
// images: the screens are drawn by osm_screens.cpp, see UI::initOsmScreens(). UI::isOsmTheme()
// recognises the theme by the missing images.
class ThemeOSM : public Theme {
  public:
    ThemeOSM()
    {
        setInitscreen2(nullptr);
        setMiningscreen2(nullptr);
        setPortalscreen(nullptr);
        setBtcscreen(nullptr);
        setSettingsscreen(nullptr);
        setSplashscreen2(nullptr);
        setGlobalstats(nullptr);
    }
};
