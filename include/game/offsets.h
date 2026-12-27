#pragma once

#include <array>
#include <cstdint>

#define PAT_BOX_READER \
  "\x48\x83\xEC\x08\x4C\x8B\xC1\x48\x85\xD2\x0F\x85\x00\x00\x00\x00\x89\x91\x40\x01\x00\x00\xB0\x01\x48\x89\x91\x00\x01\x00\x00", \
  "xxxxxxxxxxxx????xxxxxxxxxxxxxxx", \
  "BOX_READER"

#define PAT_COMBO_GET \
  "\x40\x55\x53\x56\x41\x54\x41\x55\x48\x8D\x6C\x24\xC9\x48\x81\xEC\xB0\x00\x00\x00\x83\xB9\xF4\xF1\x2F\x00\x00\x4D\x8B\xE0\x4C\x89\x45\xCF\x4C\x8B\xEA\x48\x8B\xD9\x74\x23\x48\x8D\x91\xF0\xC8\x2F\x00", \
  "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", \
  "COMBO_GET"
#define PAT_COMBO_LOAD \
  "\x40\x55\x53\x41\x54\x41\x56\x41\x57\x48\x8D\x6C\x24\xC9\x48\x81\xEC\xB0\x00\x00\x00\x83\xB9\xF4\xF1\x2F\x00\x00\x4C\x8D\xA1\x50\xC5\x2F\x00\x4D\x8B\xF0\x48\x89\x55\xCF\x4C\x8B\xFA\x48\x8B\xD9", \
  "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", \
  "COMBO_LOAD"
#define PAT_COMBO_KEPT_COUNT \
  "\x33\xD2\x48\x81\xC1\x20\xDF\x79\x01\x44\x8D\x4A\x02\x0F\x1F\x00\x80\xB9\xA0\x47\xFF\xFF\x00\x8D\x42\x01", \
  "xxxxxxxxxxxxxxxxxxxxxxxxxx", \
  "COMBO_KEPT_COUNT"
#define PAT_COMBO_KEPT_SLOT \
  "\x45\x33\xC0\x4C\x8B\xD1\x45\x8B\xC8\x41\x8B\xD0\x48\x81\xC1\xC0\x26\x79\x01\xB8\xFF\xFF\xFF\xFF", \
  "xxxxxxxxxxxxxxxxxxxxxxxx", \
  "COMBO_KEPT_SLOT"
#define PAT_COMBO_REQUEST_SAVE \
  "\x48\x89\x5C\x24\x10\x57\x48\x83\xEC\x20\x0F\xB6\xB9\xAC\x29\x82\x02\x48\x8B\xD9\x40\x84\xFF\x74\x3C", \
  "xxxxxxxxxxxxxxxxxxxxxxxxx", \
  "COMBO_REQUEST_SAVE"
#define PAT_COMBO_NET_MANAGER_CALL \
  "\xE8\x00\x00\x00\x00\x8B\x53\x6C\x33\xED\x8B\x8B\x34\x0A\x00\x00\x83\xFA\xFF\x48\x8B\xF0", \
  "x????xxxxxxxxxxxxxxxxx", \
  "COMBO_NET_MANAGER_CALL"
#define PAT_COMBO_ON_LOADED_SITE \
  "\x8B\x83\x34\x0A\x00\x00\x89\x87\x94\x00\x00\x00\x48\x8D\x05\x00\x00\x00\x00", \
  "xxxxxxxxxxxxxxx????", \
  "COMBO_ON_LOADED_SITE"
#define PAT_COMBO_GAME_TEXT \
  "\x48\x89\x5C\x24\x08\x48\x89\x74\x24\x10\x48\x89\x7C\x24\x18\x4C\x89\x74\x24\x20\x55\x48\x8D\x6C\x24\xA9\x48\x81\xEC\x90\x00\x00\x00\x45\x84\xC0", \
  "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", \
  "COMBO_GAME_TEXT"
#define PAT_COMBO_TO_STRING \
  "\x40\x53\x48\x83\xEC\x20\x48\x8B\xD9\xE8\x00\x00\x00\x00\x48\x8B\x0B\x48\x8B\x01\x48\x83\xC4\x20\x5B\x48\xFF\x60\x10\xCC\xCC\xCC", \
  "xxxxxxxxxx????xxxxxxxxxxxxxxxxxx", \
  "COMBO_TO_STRING"
#define PAT_COMBO_STAGE_KEY \
  "\x48\x89\x5C\x24\x18\x48\x89\x6C\x24\x20\x56\x48\x83\xEC\x20\x33\xDB\x8B\xEA\x48\x8B\xF1\x83\xFA\x05\x75\x4D\x48\x89\x19\x8D\x55\x0B", \
  "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", \
  "COMBO_STAGE_KEY"
#define PAT_COMBO_INPUT_KEY \
  "\x40\x55\x53\x56\x57\x41\x54\x41\x56\x41\x57\x48\x8D\x6C\x24\x80\x48\x81\xEC\x80\x01\x00\x00\x48\x8B\x05\x00\x00\x00\x00\x48\x33\xC4\x48\x89\x45\x70\x48\x8B\xF2\x48\x8B\xF9\x49\x8B\xD0\x48\x8D\x4C\x24\x50\x45\x8B\xF9", \
  "xxxxxxxxxxxxxxxxxxxxxxxxxx????xxxxxxxxxxxxxxxxxxxxxxxx", \
  "COMBO_INPUT_KEY"
#define PAT_COMBO_INPUT_ORDER_FLAG \
  "\x44\x39\x35\x00\x00\x00\x00\x75\x4D\x44\x8D\x43\xFF\x85\xDB\x75", \
  "xxx????xxxxxxxxx", \
  "COMBO_INPUT_ORDER_FLAG"

#define PAT_TRIAL_REQUEST_CTOR \
  "\x48\x89\x5C\x24\x08\x57\x48\x83\xEC\x20\x48\x8D\x41\x0C\x33\xFF\xC6\x40\x14\x00\x48\x8D\x50\x48", \
  "xxxxxxxxxxxxxxxxxxxxxxxx", \
  "TRIAL_REQUEST_CTOR"
#define PAT_TRIAL_SIDE_FILL \
  "\x48\x89\x5C\x24\x08\x48\x89\x6C\x24\x10\x56\x57\x41\x54\x41\x56\x41\x57\x48\x83\xEC\x20\x4C\x8B\xF1\x48\x63\xEA\x48\x8B\x09\x45\x8B\xE0\x45\x33\xC0\x8B\xD5\x45\x0F\xB6\xF9", \
  "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", \
  "TRIAL_SIDE_FILL"
#define PAT_TRIAL_SUBMIT \
  "\x40\x53\x48\x83\xEC\x20\x80\x3D\x00\x00\x00\x00\x00\x48\x8B\xD9\x74\x3D\xE8\x00\x00\x00\x00\x84\xC0\x75\x34\x48\x8B\xD3\x48\x8D\x0D\x00\x00\x00\x00\xE8\x00\x00\x00\x00\x33\xC0\x33\xD2\xB1\x01\x89\x05\x00\x00\x00\x00\x89\x05\x00\x00\x00\x00", \
  "xxxxxxxx????xxxxxxx????xxxxxxxxxx????x????xxxxxxxx????xx????", \
  "TRIAL_SUBMIT"
#define PAT_COMBO_MAKER_STATE_SITE \
  "\x48\x8B\x1D\x00\x00\x00\x00\xE8\x00\x00\x00\x00\x48\x8B\xC8\x45\x33\xC9\x45\x33\xC0\x33\xD2\xE8\x00\x00\x00\x00\x48\x8D\x93\xE0\x8C\x75\x01", \
  "xxx????x????xxxxxxxxxxxx????xxxxxxx", \
  "COMBO_MAKER_STATE_SITE"
#define PAT_COMBO_MAKER_TEMP_SITE \
  "\xE8\x00\x00\x00\x00\x48\x8B\xC8\xE8\x00\x00\x00\x00\x48\x8B\xC8\x48\x8B\xF8\xE8\x00\x00\x00\x00\xC6\x07\x01", \
  "x????xxxx????xxxxxxx????xxx", \
  "COMBO_MAKER_TEMP_SITE"
#define PAT_COMBO_MAKER_BGM \
  "\x40\x53\x48\x83\xEC\x30\x8B\xD9\x83\xF9\x01\x75\x7C\x83\xFA\x15\x0F\x84\x00\x00\x00\x00\x48\x8B", \
  "xxxxxxxxxxxxxxxxxx????xx", \
  "COMBO_MAKER_BGM"
#define PAT_CHARA_OWNED \
  "\x40\x53\x48\x83\xEC\x20\x8B\xD9\x83\xF9\x00\x75\x08\x32\xC0\x48\x83\xC4\x20\x5B\xC3", \
  "xxxxxxxxxx?xxxxxxxxxx", \
  "CHARA_OWNED"
#define PAT_SAVE_ROOT \
  "\x48\x8B\x3D\x00\x00\x00\x00\x48\x81\xC7\xE0\x8C\x75\x01", \
  "xxx????xxxxxxx", \
  "SAVE_ROOT"
#define PAT_CHARA_OWNER \
  "\x48\x8B\x05\x00\x00\x00\x00\x0F\xB6\x98\xF4\x02\x00\x00\xE8\x00\x00\x00\x00\x48\x69\xD3\x20\xFF\x0A\x00\x0F\xB6\x84\x02\x7E\x6D\x27\x00\x3B\x87\xF4\x00\x00\x00\x0F\x85\x00\x00\x00\x00\x48\x8D\x0D\x00\x00\x00\x00", \
  "xxx????xxxxxxxx????xxxxxxxxxxxxxxxxxxxxxxx????xxx????", \
  "CHARA_OWNER"
#define PAT_TRAINING_REFRESH \
  "\x40\x55\x53\x48\x8D\xAC\x24\x78\xFC\xFF\xFF\x48\x81\xEC\x88\x04\x00\x00\x48\x8B\x05\x00\x00\x00\x00\x48\x33\xC4\x48\x89\x85\x70\x03\x00\x00\x48\x8B\xD9\xE8\x00\x00\x00\x00", \
  "xxxxxxxxxxxxxxxxxxxxx????xxxxxxxxxxxxxx????", \
  "TRAINING_REFRESH"
#define PAT_TRAINING_POS_SIDE \
  "\x48\x89\x5C\x24\x10\x48\x89\x6C\x24\x18\x48\x89\x74\x24\x20\x57\x48\x81\xEC\x30\x04\x00\x00\x48\x8B\x05\x00\x00\x00\x00\x48\x33\xC4\x48\x89\x84\x24\x20\x04\x00\x00\x48\x8B\xD9\x40\x32\xFF\x48\x8D\x0D\x00\x00\x00\x00", \
  "xxxxxxxxxxxxxxxxxxxxxxxxxx????xxxxxxxxxxxxxxxxxxxx????", \
  "TRAINING_POS_SIDE"
#define PAT_BATTLE_VERSION \
  "\x40\x53\x48\x83\xEC\x20\x48\x83\x3D\x00\x00\x00\x00\x00\xBB\x00\x00\x00\x00\x74\x20", \
  "xxxxxxxxx????xx?xxxxx", \
  "BATTLE_VERSION"
#define PAT_RISC_DAMAGE_A \
  "\x40\xF6\xC7\x04\x74\x00\x8B\x3D\x00\x00\x00\x00\xE8\x00\x00\x00\x00\xB9\x78\x00\x00\x00\x83\xF8\x24\x0F\x42\xF9", \
  "xxxxx?xx????x????xxxxxxxxxxx", \
  "RISC_DAMAGE_A"
#define PAT_RISC_DAMAGE_B \
  "\x40\xF6\xC7\x01\x74\x00\x8B\x3D\x00\x00\x00\x00\xE8\x00\x00\x00\x00\xB9\x6E\x00\x00\x00\xEB", \
  "xxxxx?xx????x????xxxxxx", \
  "RISC_DAMAGE_B"
#define PAT_TRAINING_POSITION \
  "\x48\x8B\xC4\x55\x53\x56\x57\x41\x54\x41\x55\x41\x56\x41\x57\x48\x8D\x68\xB8\x48\x81\xEC\x08\x01\x00\x00\x0F\x29\x70\xA8\x0F\x29\x78\x98\x44\x0F\x29\x40\x88\x48\x8B\x05\x00\x00\x00\x00\x48\x33\xC4\x48\x89\x45\xC8\x48\x8B\x45\x70\x4C\x8D\x6C\x24\x78", \
  "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx????xxxxxxxxxxxxxxxx", \
  "TRAINING_POSITION"

#define PAT_AHUD_VTABLE \
  "\x48\x8D\x05\x00\x00\x00\x00\xC6\x83\x18\x03", \
  "xxx????xxxx", \
  "AHUD_VTABLE"
#define PAT_CAMERA_UPDATE_CHECK \
  "\x48\x8B\x89\xC0\x02\x00\x00\x48\x85\xC9\x74\x0A\x48\x8B\x01\x48\xFF\xA0\x80\x06\x00\x00", \
  "xxxxxxxxxxxxxxxxxxxxxx", \
  "CAMERA_UPDATE_CHECK"
#define PAT_FRAME_COUNTER \
  "\x48\x8B\x05\x00\x00\x00\x00\x48\xFF\xC0\x48\x89\x05\x00\x00\x00\x00\x48\x83\xF8\x06", \
  "xxx????xxxxxx????xxxx", \
  "FRAME_COUNTER"
#define PAT_WORLD_TICK \
  "\x48\x8B\xC4\x55\x53\x56\x57\x41\x54\x41\x55\x41\x56\x41\x57\x48\x8D\xA8\x38\xFE\xFF\xFF\x48\x81\xEC\x88\x02\x00\x00\x0F\x29\x70\xA8\x48\x8B\xF9", \
  "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", \
  "WORLD_TICK"
#define PAT_ROLLBACK_CTOR \
  "\x48\x89\x5C\x24\x08\x48\x89\x6C\x24\x10\x48\x89\x74\x24\x18\x57\x41\x54\x41\x55\x41\x56\x41\x57\x48\x83\xEC\x20\x45\x33\xF6\x48\x63\xEA\x4C\x8B\xF9\x4C\x8D\x61\x48", \
  "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", \
  "ROLLBACK_CTOR"
#define PAT_UPDATE_BATTLE \
  "\x40\x53\x57\x41\x54\x41\x55\x48\x81\xEC\x88\x00\x00\x00", \
  "xxxxxxxxxxxxxx", \
  "UPDATE_BATTLE"
#define PAT_MATCH_START \
  "\x48\x89\x5c\x24\x10\x55\x56\x57\x41\x54\x41\x55\x41\x56\x41\x57\x48\x8d\x6c\x24\xf0\x48\x81\xec\x10\x01\x00\x00\x0f\x29\xb4\x24", \
  "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", \
  "MATCH_START"
#define PAT_UPDATE_BATTLE_INPUT \
  "\x0F\xB7\x41\x02\x44\x0F\xB7\xD2", \
  "xxxxxxxx", \
  "UPDATE_BATTLE_INPUT"
#define PAT_UPDATE_SYSTEM \
  "\x48\x89\x5C\x24\x00\x48\x89\x74\x24\x00\x57\x48\x83\xEC\x00\x33\xDB\x48\x8B\xF1\x8B\xFB", \
  "xxxx?xxxx?xxxx?xxxxxxx", \
  "UPDATE_SYSTEM"
#define PAT_UPDATE_REPLAY \
  "\x40\x53\x41\x56\x48\x83\xEC\x68\x45\x32\xF6", \
  "xxxxxxxxxxx", \
  "UPDATE_REPLAY"
#define PAT_UPDATE_ON_PRE_TICK \
  "\xE8\x00\x00\x00\x00\x33\xED\xC6\x86", \
  "x????xxxx", \
  "UPDATE_ON_PRE_TICK"
#define PAT_KEY_CONFIG_LOOKUP \
  "\x48\x89\x6C\x24\x20\x56\x57\x41\x57\x48\x83\xEC\x60\x48\x8B\x05\x00\x00\x00\x00\x48\x33\xC4\x48\x89\x44\x24\x58\x8B\x05\x00\x00\x00\x00\x8B\xE9\x4C\x63\xFA\x85\xC9\x74\x06", \
  "xxxxxxxxxxxxxxxx????xxxxxxxxxx????xxxxxxxxx", \
  "KEY_CONFIG_LOOKUP"
#define PAT_ONLINE_USERS_DONE \
  "\x40\x55\x56\x41\x56\x41\x57\x48\x8D\xAC\x24\x38\xF0\xFF\xFF\xB8\xC8\x10\x00\x00\xE8\x00\x00\x00\x00\x48\x2B\xE0\x48\x8B\x05\x00\x00\x00\x00\x48\x33\xC4\x48\x89\x85\xB0\x0F\x00\x00\x48\x63\xF2\x4D\x8B\xF9\x4C\x8B\xF1\x45\x84\xC0\x0F\x84\xE3\x01\x00\x00\x41\x83\x79\x08\x00\x7F\x0B\x41\x83\x79\x18\x01\x0F\x8E\xD1\x01\x00\x00\x4C\x8B\x09\x48\x89\x9C\x24\x00\x11\x00\x00\x48\x89\xBC\x24\xC0\x10\x00\x00\x33\xFF\x41\x8B\x81\xA0\x0D\x00\x00\x41\x3B\x81\xCC\x0D\x00\x00\x74\x57\x49\x63\x91\xE0\x0D\x00\x00\x4D\x8D\x81\xD0\x0D\x00\x00\x49\x8B\x48\x08\x48\xFF\xCA\x48\x23\xD6\x48\x85\xC9\x4C\x0F\x45\xC1\x41\x8B\x04\x90", \
  "xxxxxxxxxxxxxxxxxxxxx????xxxxxx????xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", \
  "ONLINE_USERS_DONE"

#define PAT_GET_GAME_MODE \
  "\x0F\xB6\x81\xF0\x02\x00\x00\xC3", \
  "xxxxxxxx", \
  "GET_GAME_MODE"

#define PAT_HANDSHAKE_LOCAL_SITE_A \
  "\xE8\x00\x00\x00\x00\x0F\xB7\xD0\x49\x63\x86\xE0\x00\x00\x00\x48\x83\xC0\x24\x49\x8D\x0C\x86", \
  "x????xxxxxxxxxxxxxxxxxx", \
  "HANDSHAKE_LOCAL_SITE_A"
#define PAT_HANDSHAKE_LOCAL_SITE_B \
  "\xE8\x00\x00\x00\x00\x0F\xB7\xD0\xEB\x19\x0F\xB6\x89\xF3\x02\x00\x00\x45\x33\xC0", \
  "x????xxxxxxxxxxxxxxx", \
  "HANDSHAKE_LOCAL_SITE_B"
#define PAT_HANDSHAKE_LOCAL_SITE_C \
  "\xE8\x00\x00\x00\x00\x0F\xB7\xD0\xEB\x03\x41\x8B\xD5\x48\x8D\x4D\x40\xE8", \
  "x????xxxxxxxxxxxxx", \
  "HANDSHAKE_LOCAL_SITE_C"
#define PAT_ONLINE_ABORT \
  "\x48\x89\x5C\x24\x08\x57\x48\x83\xEC\x20\x8B\xF9\xE8\x00\x00\x00\x00\x48\x8D\x4C\x24\x38", \
  "xxxxxxxxxxxxx????xxxxx", \
  "ONLINE_ABORT"
#define PAT_TO_REC_FLAG \
  "\x89\x54\x24\x00\x89\x4C\x24\x00\x53\x55\x56\x57\x41\x54\x41\x55\x41\x56\x41\x57\x48\x83\xEC\x00\x8B\xFA", \
  "xxx?xxx?xxxxxxxxxxxxxxx?xx", \
  "TO_REC_FLAG"

#define PAT_GET_VIEW_POINT \
  "\x4C\x8B\xDC\x49\x89\x5B\x20\x55\x56\x57\x48\x81\xEC\x00\x00\x00\x00\x48\x8B\x05\x00\x00\x00\x00\x48\x33\xC4\x48\x89\x84\x24\x00\x00\x00\x00\x41\x0F", \
  "xxxxxxxxxxxxx????xxx????xxxxxxx????xx", \
  "GET_VIEW_POINT"

#define PAT_SAVE_BACKUP \
  "\x48\x89\x74\x24\x00\x57\x48\x83\xEC\x00\x8B\x41\x00\x48\x8B\xF9\xFF\xC0", \
  "xxxx?xxxx?xx?xxxxx", \
  "SAVE_BACKUP"
#define PAT_ROLLBACK \
  "\x48\x89\x5C\x24\x00\x48\x89\x6C\x24\x00\x41\x56\x48\x83\xEC\x00\x8B\x81", \
  "xxxx?xxxx?xxxxx?xx", \
  "ROLLBACK"
#define PAT_NETPLAY_CLEANUP_SITE \
  "\xE8\x00\x00\x00\x00\x48\x8B\xC8\xE8\x00\x00\x00\x00\xE8\x00\x00\x00\x00\x48\x8B\xC8\xE8\x00\x00\x00\x00\xE8\x00\x00\x00\x00\x84\xC0", \
  "x????xxxx????x????xxxx????x????xx", \
  "NETPLAY_CLEANUP_SITE"
#define PAT_LINK_FX \
  "\x40\x55\x53\x56\x41\x54\x41\x56\x48\x8D\x6C\x24\xC0\x48\x81\xEC\x40\x01\x00\x00\x33\xDB\xC6\x81\xF8\x3D\x00\x00\x00\x45\x33\xC9\x48\x89\x99\x18\x3E\x00\x00\x48\x89\x99\x20\x3E\x00\x00", \
  "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx", \
  "LINK_FX"
#define PAT_LINK_FX_WITH_ARGS \
  "\x40\x55\x56\x41\x56\x41\x57\x48\x8D\x6C\x24\x88\x48\x81\xEC\x78\x01\x00\x00\x41\xB1\x01\x41\xB8\x17\x00\x00\x00\x4C\x8B\xF2\x48\x8B\xF1\xE8\x00\x00\x00\x00\x45\x33\xFF\x84\xC0", \
  "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxxx????xxxxx", \
  "LINK_FX_WITH_ARGS"
#define PAT_LINK_MODEL \
  "\x48\x89\x5C\x24\x18\x55\x56\x57\x48\x81\xEC\x70\x01\x00\x00\x48\x8B\x05\x00\x00\x00\x00\x48\x33\xC4\x48\x89\x84\x24\x60\x01\x00\x00\x48\x8B\x05\x00\x00\x00\x00\x48\x8B\xF2\x48\x8B\xF9", \
  "xxxxxxxxxxxxxxxxxx????xxxxxxxxxxxxxx????xxxxxx", \
  "LINK_MODEL"
#define PAT_LINK_COMMON_FX_MODEL \
  "\x40\x56\x57\x48\x81\xEC\x78\x01\x00\x00\x48\x8B\x05\x00\x00\x00\x00\x48\x33\xC4\x48\x89\x84\x24\x60\x01\x00\x00\xC6\x44\x24\x28\x00\x41\xB1\x01\x45\x33\xC0\xC6\x44\x24\x20\x00", \
  "xxxxxxxxxxxxx????xxxxxxxxxxxxxxxxxxxxxxxxxxx", \
  "LINK_COMMON_FX_MODEL"
#define PAT_LINK_BLUEPRINT_MODEL \
  "\x48\x89\x74\x24\x20\x57\x48\x81\xEC\x70\x01\x00\x00\x48\x8B\x05\x00\x00\x00\x00\x48\x33\xC4\x48\x89\x84\x24\x60\x01\x00\x00\xC6\x44\x24\x28\x01\x45\x33\xC9\x45\x33\xC0\xC6\x44\x24\x20\x00", \
  "xxxxxxxxxxxxxxxx????xxxxxxxxxxxxxxxxxxxxxxxxxxx", \
  "LINK_BLUEPRINT_MODEL"
#define PAT_DANGER_SHOW_SITE \
  "\x0F\xBF\x87\x06\x9D\x00\x00\x40\x84\xED\x75\x00\x6B\xD0\x64\x3B\xCA\x7E\x00\x0F\xB6\x4F\x4C\x45\x33\xC0\x41\x8D\x50\x02\xE8", \
  "xxxxxxxxxxx?xxxxxx?xxxxxxxxxxxx", \
  "DANGER_SHOW_SITE"
#define PAT_DANGER_HIDE_SITE \
  "\x6B\xC0\x64\x3B\xC8\x7F\x00\x0F\xB6\x4F\x4C\xE8", \
  "xxxxxx?xxxxx", \
  "DANGER_HIDE_SITE"
#define PAT_GAME_KEY_TO_REC_FLAG \
  "\x89\x54\x24\x00\x89\x4C\x24\x00\x53\x55\x56\x57\x41\x54\x41\x55\x41\x56\x41\x57\x48\x83\xEC\x00\x8B\xFA", \
  "xxx?xxx?xxxxxxxxxxxxxxx?xx", \
  "GAME_KEY_TO_REC_FLAG"
#define PAT_GET_REPLAY_MANAGER \
  "\x48\x8D\x05\x00\x00\x00\x00\xC3\xCC\xCC\xCC\xCC\xCC\xCC\xCC\xCC\x48\x63\xC1", \
  "xxx????xxxxxxxxxxxx", \
  "GET_REPLAY_MANAGER"
#define PAT_IS_BATTLE_SITE \
  "\x48\x63\xE8\xE8\x00\x00\x00\x00\x84\xC0\x75\x22\xE8\x00\x00\x00\x00\x84\xC0\x75\x19", \
  "xxxx????xxxxx????xxxx", \
  "IS_BATTLE_SITE"

#define PAT_PICK_HISTORY_SITE \
  "\xC6\x05\x00\x00\x00\x00\x01\x48\x8D\xB1\x00\x00\x00\x00\x0F\x10\x06", \
  "xx????xxxx????xxx", \
  "PICK_HISTORY_SITE"

#define PAT_GWORLD \
  "\x0F\x2E\x00\x74\x00\x48\x8B\x1D\x00\x00\x00\x00\x48\x85\xDB\x74", \
  "xx?x?xxx????xxxx", \
  "GWORLD"
#define PAT_SCENE_CAMERA_TRANSFORM \
  "\x4D\x85\xC0\x74\x15\xF2\x41\x0F", \
  "xxxxxxxx", \
  "SCENE_CAMERA_TRANSFORM"
#define PAT_ENTITY_IS_ACTIVE \
  "\xF7\x81\x00\x00\x00\x00\x00\x00\x00\x04\x0F", \
  "xx????xxxxx", \
  "ENTITY_IS_ACTIVE"
#define PAT_ENTITY_IS_PUSHBOX_ACTIVE \
  "\x48\x8B\xCB\xE8\x00\x00\x00\x00\x84\xC0\x74\x00\xF7\x83", \
  "xxxx????xxx?xx", \
  "ENTITY_IS_PUSHBOX_ACTIVE"
#define PAT_ENTITY_GET_POS_X \
  "\xF3\x0F\x59\xC2\xF3\x0F\x5C\xD8\xF3\x0F\x2C\xFB", \
  "xxxxxxxxxxxx", \
  "ENTITY_GET_POS_X"
#define PAT_ENTITY_GET_POS_Y \
  "\x3D\x00\x08\x04\x00\x75\x18", \
  "xxxxxxx", \
  "ENTITY_GET_POS_Y"
#define PAT_ENTITY_PUSHBOX_WIDTH \
  "\xB8\x78\x00\x00\x00\x48\x83\xC4\x20\x5B\xC3", \
  "xxxxxxxxxxx", \
  "ENTITY_PUSHBOX_WIDTH"
#define PAT_ENTITY_PUSHBOX_HEIGHT \
  "\xB8\x64\x00\x00\x00\x48\x83\xC4\x20\x5B\xC3", \
  "xxxxxxxxxxx", \
  "ENTITY_PUSHBOX_HEIGHT"
#define PAT_ENTITY_PUSHBOX_BOTTOM \
  "\x48\x0F\x44\xD8\x8B\x83\x00\x00\x00\x00\x48\x83\xC4\x20\x5B\xC3\x33\xC0\x48\x83\xC4\x20\x5B\xC3", \
  "xxxxxx????xxxxxxxxxxxxxx", \
  "ENTITY_PUSHBOX_BOTTOM"
#define PAT_ENTITY_GET_PUSHBOX \
  "\x99\x48\x8B\xCB\x2B\xC2\xD1\xF8\x44", \
  "xxxxxxxxx", \
  "ENTITY_GET_PUSHBOX"

#define PAT_SCRIPT_WALKER \
  "\xBE\x02\x20\x00\x3B\x48\x8D\x2D\x00\x00\x00\x00\x41\x8B\x00\x83\xF8\x02\x74\x55", \
  "xxxxxxxx????xxxxxxxx", \
  "SCRIPT_WALKER"
#define PAT_SCRIPT_GET_OPERAND_VALUE \
  "\x41\x56\x48\x83\xEC\x30\x83\x3A\x00\x4C\x8B\xF1\x75\x0A\x8B\x42\x04\x48\x83\xC4\x30", \
  "xxxxxxxxxxxxxxxxxxxxx", \
  "SCRIPT_GET_OPERAND_VALUE"

#define PAT_TRAINING_REC_SLOTS \
  "\x48\x8B\x05\x00\x00\x00\x00\x48\x05\xD4\x84\x02\x00", \
  "xxx????xxxxxx", \
  "TRAINING_REC_SLOTS"

namespace gamepos {
  namespace recipe {
    constexpr int reset_request = 0x1EBA;
    constexpr int match_name = 0x2558;
    constexpr int match_cond = 0x2568;
    constexpr int show_name = 0x2578;
    constexpr int progress = 0x2588;
    constexpr int flag = 0x2598;
    constexpr int show_cond = 0x25A8;
    constexpr int done = 0x25B8;
    constexpr int stamp = 0x25C8;
    constexpr int separator = 0x25D0;
    constexpr int version = 0x25D8;
  }
  namespace save {
    constexpr int recipe_slot_size = 0x888;
    constexpr int dummy_block_size = 0x3240;
    constexpr int training_settings = 0x282D4;
    constexpr int training_slots = 0x284D4;
    constexpr int dummy_blocks = 0x66D930;
    constexpr int recipe_slots = 0x7B7E10;
    constexpr int combo_list_own = 0x1758CE0;
    constexpr int combo_list_kept = 0x17926C0;
    constexpr int combo_list_created = 0x1C12C40;
    constexpr int job = 0x2822190;
    constexpr int enabled = 0x28229AC;
  }
  namespace combo_block {
    constexpr int number = 0x8;
    constexpr int creator = 0x2A;
    constexpr int title = 0x86;
    constexpr int version = 0xF0;
    constexpr int chara = 0xF4;
    constexpr int dummy_chara = 0xF8;
    constexpr int stage = 0xFC;
    constexpr int nexus = 0x10C;
    constexpr int dummy_nexus = 0x10D;
    constexpr int match_cond = 0x148;
    constexpr int match_name = 0x248;
    constexpr int show_name = 0xA48;
    constexpr int show_cond = 0x1288;
    constexpr int settings = 0x12C8;
    constexpr int rec_dir = 0x14CC;
    constexpr int rec_frames = 0x14D0;
    constexpr int rec_flags = 0x14D8;
    constexpr int dummy = 0x29F0;
    constexpr int size = 0x5C30;
  }
  namespace common {
    constexpr int mode = 0x2F0;
    constexpr int mode_before = 0x2F2;
    constexpr int local_side = 0x2F4;
    constexpr int stage = 0x370;
    constexpr int bgm = 0x37C;
    constexpr int side_entries = 0x4D0;
    constexpr int lobby_field = 0xAE0;
    constexpr int lobby_flag = 0xB70;
  }
  namespace side_entry {
    constexpr int nexus = 0x29;
    constexpr int chara = 0x2A;
    constexpr int color = 0x2B;
    constexpr int flags_0 = 0x30;
    constexpr int flags_1 = 0x44;
    constexpr int flags_2 = 0x58;
  }
  namespace chara_owner {
    constexpr int local_side = 0x2F4;
  }
  namespace engine {
    constexpr int input_size = 0x7E;
    constexpr int stage_changing = 0x156;
    constexpr int danger = 0x170;
    constexpr int side_stride = 0x198;
    constexpr int can_act = 0x330;
    constexpr int inputs = 0x3868;
    constexpr int frame = 0x3E84;
    constexpr int side_block_stride = 0xAFF20;
    constexpr int side_block_chara = 0x276D7E;
  }
  namespace fight_request {
    constexpr int member_color = 0x4;
    constexpr int sides = 0xC;
    constexpr int member_flags = 0x14;
    constexpr int member_stride = 0x18;
    constexpr int side_stride = 0x48;
    constexpr int bgm = 0x9C;
    constexpr int stage = 0xA0;
    constexpr int text = 0xA8;
    constexpr int size = 0x100;
  }
  namespace net {
    constexpr int has_session = 0x2F4184;
    constexpr int load_response = 0x2FC550;
    constexpr int search_response = 0x2FC8F0;
    constexpr int current_api = 0x2FF1F4;
  }
  namespace search_request {
    constexpr int page = 0x8;
    constexpr int sort_by = 0xC;
    constexpr int sort_order = 0x10;
    constexpr int per_page = 0x14;
    constexpr int made_by = 0x18;
    constexpr int creators_begin = 0x20;
    constexpr int creators_end = 0x28;
    constexpr int creators_cap = 0x30;
    constexpr int chara = 0x38;
    constexpr int chara_nexus = 0x3C;
    constexpr int vs = 0x40;
    constexpr int vs_nexus = 0x44;
    constexpr int cleared = 0x48;
    constexpr int version = 0x4C;
    constexpr int type = 0x50;
    constexpr int number = 0x54;
    constexpr int tags_begin = 0x58;
    constexpr int tags_end = 0x60;
    constexpr int tags_cap = 0x68;
    constexpr int platform = 0x70;
    constexpr int size = 0x78;
  }
  namespace fetch_request {
    constexpr int number = 0x8;
    constexpr int platform = 0xC;
  }
  namespace response {
    constexpr int status = 0xA8;
    constexpr int data = 0xB0;
    constexpr int data_end = 0xB8;
  }
  namespace search_result {
    constexpr int number = 0x0;
    constexpr int title = 0x8;
    constexpr int chara = 0x28;
    constexpr int nexus = 0x2C;
    constexpr int vs_chara = 0x30;
    constexpr int vs_nexus = 0x34;
    constexpr int creator_id = 0x38;
    constexpr int author = 0x58;
    constexpr int platform = 0xB8;
    constexpr int downloads = 0xE0;
    constexpr int likes = 0xE4;
    constexpr int clear_rate = 0xE8;
    constexpr int cleared = 0xEC;
    constexpr int stage = 0xF0;
    constexpr int version = 0xF4;
    constexpr int comment = 0xF8;
    constexpr int steps = 0x118;
    constexpr int tags_begin = 0x138;
    constexpr int tags_end = 0x140;
    constexpr int size = 0x150;
  }
  namespace store_request {
    constexpr int result = 0x88;
    constexpr int number = 0x8C;
    constexpr int official = 0x90;
    constexpr int cleared = 0x91;
    constexpr int platform = 0x94;
    constexpr int size = 0x98;
  }
  namespace entity {
    constexpr int is_player = 0x20;
    constexpr int spawn_args_size = 0x6C;
    constexpr int vt_unlink = 0xB8;
    constexpr int hp = 0x12A4;
    constexpr int sprite_name = 0x1348;
    constexpr int spawn_args = 0x3DF8;
    constexpr int model_link = 0x43F0;
    constexpr int fx_link = 0x4418;
    constexpr int fx_name = 0x51AC;
    constexpr int fx_source = 0x51CC;
    constexpr int fx_with_args = 0x51D0;
    constexpr int fx_args = 0x51D4;
    constexpr int fx_saved = 0x5240;
    constexpr int fx_started = 0x5244;
    constexpr int model_name = 0x526C;
    constexpr int model_saved = 0x528C;
    constexpr int model_shared = 0x528D;
    constexpr int model_common_fx = 0x528E;
    constexpr int model_team = 0x528F;
    constexpr int model_blueprint = 0x5290;
    constexpr int model_started = 0x5294;
    constexpr int fx_start_time = 0x5510;
    constexpr int fx_played = 0x5514;
    constexpr int fx_link_cleared = 0x5584;
    constexpr int danger_threshold = 0x9D06;
    constexpr int wall_damage = 0xD8B0;
  }
  namespace fx_actor {
    constexpr int vt_cleanup = 0x340;
    constexpr int flags = 0x432;
    constexpr int owner = 0x668;
  }
  namespace model_actor {
    constexpr int owner = 0x29C98;
    constexpr int unlinked = 0x2A094;
  }
  namespace backup_slot {
    constexpr int objects = 0x3EB0;
    constexpr int objects_b = 0x3EB8;
    constexpr int inline_skip = 0x6E20;
    constexpr int size = 0x8760;
  }
  namespace online_sub {
    constexpr int users_items = 0xD98;
    constexpr int users_num = 0xDA0;
    constexpr int users_free = 0xDCC;
    constexpr int users_hash_inline = 0xDD0;
    constexpr int users_hash = 0xDD8;
    constexpr int users_hash_size = 0xDE0;
  }
  namespace system {
    constexpr int battle_key = 0x1F8;
  }
  namespace key_controller {
    constexpr int vt_just_pressed = 0x60;
  }
  namespace game_state {
    constexpr int stage_manager = 0x8C8;
    constexpr int state = 0xC50;
  }
  namespace state {
    constexpr int phase = 0x118;
  }
  namespace scene {
    constexpr int wall_left = 0x134;
    constexpr int wall_right = 0x138;
    constexpr int stage_area = 0x180;
    constexpr int stage_touched = 0x188;
  }
  namespace training {
    constexpr int frame_info = 0x42D8;
  }
}

namespace gameinfo {
  constexpr int newest_version = 41;  // Battle 5.05. Character introduction versions stay unchanged.

  struct Chara { const char* code; const char* name; int first_version; };
  constexpr Chara roster[] = {
    {"SOL", "Sol", 1},
    {"KYK", "Ky", 1},
    {"MAY", "May", 1},
    {"AXL", "Axl", 1},
    {"CHP", "Chipp", 1},
    {"POT", "Potemkin", 1},
    {"FAU", "Faust", 1},
    {"MLL", "Millia", 1},
    {"ZAT", "Zato-1", 1},
    {"RAM", "Ramlethal", 1},
    {"LEO", "Leo", 1},
    {"NAG", "Nagoriyuki", 1},
    {"GIO", "Giovanna", 1},
    {"ANJ", "Anji", 2},
    {"INO", "I-No", 2},
    {"GLD", "Goldlewis", 4},
    {"JKO", "Jack-O'", 5},
    {"COS", "Happy Chaos", 7},
    {"BKN", "Baiken", 8},
    {"TST", "Testament", 10},
    {"BGT", "Bridget", 13},
    {"SIN", "Sin", 14},
    {"BED", "Bedman?", 16},
    {"ASK", "Asuka", 17},
    {"JHN", "Johnny", 18},
    {"ELP", "Elphelt", 20},
    {"ABA", "A.B.A", 22},
    {"SLY", "Slayer", 23},
    {"DZY", "Dizzy", 26},
    {"VEN", "Venom", 29},
    {"UNI", "Unika", 31},
    {"LUC", "Lucy", 33},
    {"USG", "Jam", 36},
    {"ABS", "Robo-Ky", 38},
    {"KAO", "Ragna", 40},
  };
  constexpr int chara_count = static_cast<int>(sizeof(roster) / sizeof(roster[0]));

  constexpr std::array<const char*, chara_count> chara_codes = [] { std::array<const char*, chara_count> a{}; for (int i = 0; i < chara_count; i++) a[i] = roster[i].code; return a; }();
  constexpr std::array<const char*, chara_count> chara_names = [] { std::array<const char*, chara_count> a{}; for (int i = 0; i < chara_count; i++) a[i] = roster[i].name; return a; }();
  constexpr std::array<uint8_t, chara_count> chara_first = [] { std::array<uint8_t, chara_count> a{}; for (int i = 0; i < chara_count; i++) a[i] = static_cast<uint8_t>(roster[i].first_version); return a; }();
}
