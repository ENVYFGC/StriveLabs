#pragma once

#include "keybinds.h"

class Keybinds
{
public:
    static const int BUTTON_COUNT = binds::COUNT;

    // Aliases into the rebindable table (see keybinds.h); rebinding updates these too.
    int& TOGGLE_FRAMEBAR_BUTTON = binds::key[binds::FRAMEBAR];
    int& TOGGLE_HITBOX_BUTTON   = binds::key[binds::HITBOXES];
    int& PAUSE_BUTTON           = binds::key[binds::PAUSE];
    int& ADVANCE_BUTTON         = binds::key[binds::ADVANCE];
    int& TOGGLE_MENU_BUTTON     = binds::key[binds::MENU];
    int& TOGGLE_SAVE_BUTTON     = binds::key[binds::SAVE];
    int& TAKEOVER_P1_BUTTON     = binds::key[binds::TAKEOVER_P1];
    int& TAKEOVER_P2_BUTTON     = binds::key[binds::TAKEOVER_P2];
    int& TOGGLE_LOAD_BUTTON     = binds::key[binds::LOAD];
    int& MENU_UP_BUTTON         = binds::key[binds::UP];
    int& MENU_DOWN_BUTTON       = binds::key[binds::DOWN];
    int& MENU_LEFT_BUTTON       = binds::key[binds::LEFT];
    int& MENU_RIGHT_BUTTON      = binds::key[binds::RIGHT];

    int getButtonIndex(int input);
    void setButtonIndex(int index, bool val);
    bool setButtonState(int input, bool val);
    bool getButtonState(int input);
    // By action, for binds that may have no key (pad only).
    bool takeAction(int action);
    bool actionState(int action) const { return action >= 0 && action < BUTTON_COUNT && buttonStates[action]; }
    void resetAction(int action) { if (action >= 0 && action < BUTTON_COUNT) buttonStates[action] = false; }
    void resetButton(int input);
    void resetButtons();
    void loadButtons();
    void checkBinds(bool await = false);
    void pollBindings(unsigned short held, unsigned short edge, unsigned long long now);
    int takePresetRequest();
    void forgetPadChords();

private:
    bool buttonStates[BUTTON_COUNT] = {};
    bool suppressRepeat[256]{};
    int presetRequest = -1;
    struct PendingChord { unsigned short mask = 0; unsigned long long until = 0; };
    PendingChord pending[BUTTON_COUNT + binds::SWITCH_COUNT + binds::PRESET_LIMIT]{};
    unsigned inputEpoch = 0;
};
