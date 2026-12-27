// StriveLabs menu, direction A: side menu on the left, the selected page on the
// right, StriveLabs colors, square corners. Included by imgui_overlay.cpp.
// Draws only from ModMenu::view(); mouse input goes back through ModMenu::click().
// Every window (main menu, popped-out pages, meters overlay) can be dragged,
// resized from its edges or bottom-right corner, minimized, and closed.

namespace menu_ui {
#include "menu/widgets.inc"
#include "menu/windows.inc"
#include "menu/framebar.inc"
#include "menu/timeline.inc"
#include "menu/file_browser_model.inc"
#include "menu/file_browser.inc"
#include "menu/file_browser_editors.inc"
#include "menu/color_helpers.inc"
#include "menu/script_boxes.inc"
#include "menu/colors.inc"
#include "menu/draw.inc"
}
