#include "keybindings.h"

#include "bind_watcher.h"
#include "imgui_overlay.h"

#include <Windows.h>
#include <bit>

int Keybinds::getButtonIndex(int input)
{
    if (input == 0) return -1;
    // Recovery after clearing every slot. Goes away when either Menu bind is assigned.
    if (input == (BindWatcherI::KEY_CTRL | BindWatcherI::KEY_SHIFT | VK_F5) && binds::menuUnassigned())
        return binds::MENU;
    for (int i = 0; i < BUTTON_COUNT; i++)  // the key with exactly these modifiers (Ctrl+O)
    {
        if (binds::key[i] == input) return i;
    }
    const int vk = input & 0xFF;  // a bind without modifiers still works with one held
    if (vk != input)
        for (int i = 0; i < binds::LEGACY_COUNT; i++)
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
    presetRequest = -1;
}

void Keybinds::loadButtons()
{
    binds::refreshFilter();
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
        // A held shortcut must not turn into frame advance or an arrow in
        // the destination layout when the user releases a modifier first.
        if (repeat && suppressRepeat[vk]) continue;
        if (!repeat) suppressRepeat[vk] = false;
        if (binds::capturing >= 0) {
            suppressRepeat[vk] = true;
            if (!repeat) binds::offerKey(key);
            if (binds::capturing < 0) break; // discard the rest of this capture batch
        }
        else if (const int s = binds::switches().keyboard(key); s >= 0) {
            suppressRepeat[vk] = true;
            if (!repeat && !typing) {presetRequest=s;break;}
        }
        else if (const auto action = getButtonIndex(key); action >= binds::LEGACY_COUNT) {
            suppressRepeat[vk] = true;
            if (!repeat && !typing) setButtonIndex(action, true);
        }
        else if (typing && (vk < VK_F1 || vk > VK_F24)) continue;
        // Held keys repeat only for frame step and the menu arrows (hold to keep stepping or scrolling).
        else if (!repeat || key == ADVANCE_BUTTON || key == binds::key[binds::BOX_STEP] || key == binds::key[binds::STEP_BACK] || key == binds::key[binds::TICK_BACK] || key == binds::key[binds::TICK_FORWARD] || key == binds::key[binds::FREE_CAMERA_WIDER] || key == binds::key[binds::FREE_CAMERA_NARROWER] || key == MENU_UP_BUTTON || key == MENU_DOWN_BUTTON
                 || key == MENU_LEFT_BUTTON || key == MENU_RIGHT_BUTTON)
            setButtonState(key, true);
    }
}

// A preset press is a boundary between two input maps. Never let a second
// action from that poll run in either layout, even if a write fails.
int Keybinds::takePresetRequest()
{
    const int value=presetRequest;
    if (value>=0) { resetButtons(); forgetPadChords(); }
    return value;
}

void Keybinds::forgetPadChords()
{
    for (auto& p:pending) p={};
    inputEpoch=binds::mappingEpoch();
}

void Keybinds::pollBindings(unsigned short held, unsigned short edge, unsigned long long now)
{
    if (binds::capturing>=0) {
        forgetPadChords();
        binds::observePad(held,edge);
        return;
    }
    if (inputEpoch!=binds::mappingEpoch()) forgetPadChords();
    const auto& nav=binds::switches();
    const bool typing=imgui_overlay::typing();
    auto trigger=[&](int action) {
        if (typing && action>=binds::LEGACY_COUNT) return;
        if (action<BUTTON_COUNT) setButtonIndex(action,true);
        else if (presetRequest<0) presetRequest=action-BUTTON_COUNT;
    };
    auto candidate=[&](int action,unsigned short m) {
        if (!(edge&m) || (held&m)!=m || (typing && action>=binds::LEGACY_COUNT)) return;
        bool wait=nav.prefix(m);
        for(int id=0;id<BUTTON_COUNT;++id) {
            const auto bigger=binds::pad[id];
            if (bigger==m || (bigger&m)!=m) continue;
            if ((held&bigger)==bigger) return;
            if (id>=binds::LEGACY_COUNT || action>=binds::LEGACY_COUNT) wait=true;
        }
        if(wait) {
            // A fully completed chord outranks its prefixes in the same poll.
            for(const auto& s:nav.cycle)if(s.pad!=m && (s.pad&m)==m && (held&s.pad)==s.pad)return;
            for(const auto& s:nav.direct)if(s.pad!=m && (s.pad&m)==m && (held&s.pad)==s.pad)return;
        }
        for(auto& old:pending)
            if(old.mask && (old.mask&m)==old.mask)old={};
        // Delay only buttons that could still complete a configured chord.
        // A tap fires on release. Unrelated buttons have no added latency.
        if(wait)pending[action]={m,now+90};
        else trigger(action);
    };
    if(edge){
        for(int a=0;a<BUTTON_COUNT;++a) candidate(a,binds::pad[a]);
        if(int s=nav.controller(held,edge);s>=0)
            candidate(BUTTON_COUNT+s, s<binds::SWITCH_COUNT?nav.cycle[s].pad:nav.direct[s-binds::SWITCH_COUNT].pad);
    }
    for(int i=0;i<BUTTON_COUNT+binds::SWITCH_COUNT+binds::PRESET_LIMIT;++i){
        auto& p=pending[i];
        if(p.mask && ((held&p.mask)!=p.mask || now>=p.until)){
            p={};
            trigger(i);
        }
    }
}
