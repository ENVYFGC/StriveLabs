#include "keybindings.h"

#include "bind_watcher.h"
#include "imgui_overlay.h"

#include <Windows.h>

int Keybinds::getButtonIndex(int input)
{
    if (input == 0) return -1;
    for (int i = 0; i < BUTTON_COUNT; i++)  // the key with exactly these modifiers (Ctrl+O)
    {
        if (binds::key[i] == input) return i;
    }
    const int vk = input & 0xFF;  // a bind without modifiers still works with one held
    if (vk != input)
        for (int i = 0; i < BUTTON_COUNT; i++)
            if (binds::key[i] == vk) return i;
    return -1;
}

void Keybinds::setButtonIndex(int index, bool val)
{
    if (index >= 0 && index < BUTTON_COUNT) buttonStates[index] = val;
}

bool Keybinds::setButtonState(int input, bool val)
{
    int index = getButtonIndex(input);
    if (index == -1) return false;
    buttonStates[index] = val;
    return true;
}

bool Keybinds::getButtonState(int input)
{
    int index = getButtonIndex(input);
    return index != -1 && buttonStates[index];
}

bool Keybinds::takeAction(int action)
{
    if (action < 0 || action >= BUTTON_COUNT || !buttonStates[action]) return false;
    buttonStates[action] = false;
    return true;
}

void Keybinds::resetButton(int input)
{
    int index = getButtonIndex(input);
    if (index != -1) buttonStates[index] = false;
}

void Keybinds::resetButtons()
{
    for (int i = 0; i < BUTTON_COUNT; i++) buttonStates[i] = false;
}

void Keybinds::loadButtons()
{
    for (int i = 0; i < BUTTON_COUNT; i++) BindWatcherI::addToFilter(binds::key[i]);
}

void Keybinds::checkBinds(bool await)
{
    auto inputs = BindWatcherI::getInputs(await);
    const bool typing = imgui_overlay::typing();
    for (const auto& input : inputs)
    {
        const bool repeat = (input & BindWatcherI::REPEAT) != 0;
        const int key = input & ~BindWatcherI::REPEAT;
        const int vk = key & 0xFF;
        if (binds::capturing >= 0) { if (!repeat) binds::offerKey(key); }
        else if (typing && (vk < VK_F1 || vk > VK_F24)) continue;
        // Held keys repeat only for frame step and the menu arrows (hold to keep stepping or scrolling).
        else if (!repeat || key == ADVANCE_BUTTON || key == binds::key[binds::BOX_STEP] || key == binds::key[binds::STEP_BACK] || key == binds::key[binds::TICK_BACK] || key == binds::key[binds::TICK_FORWARD] || key == binds::key[binds::FREE_CAMERA_WIDER] || key == binds::key[binds::FREE_CAMERA_NARROWER] || key == MENU_UP_BUTTON || key == MENU_DOWN_BUTTON
                 || key == MENU_LEFT_BUTTON || key == MENU_RIGHT_BUTTON)
            setButtonState(key, true);
    }
}
