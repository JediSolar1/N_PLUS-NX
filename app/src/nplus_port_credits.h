// nplus-nx (2026-12-11, the owner: "in the top right of the screen for the first couple of menus, put text that says
// 'Port Credits: JediSolar1 (Github)'"): the port's credit line over the first minute of the game.
#pragma once

namespace rex::ui {
class ImGuiDrawer;
}

namespace nplus {

// From the app's OnCreateDialogs.
void RegisterPortCredits(rex::ui::ImGuiDrawer* drawer);

}  // namespace nplus
