// The characters of the game that can stand for a teammate.
#pragma once
#include <array>
#include <string_view>

namespace qdp {
struct Look {
    struct Piece { const wchar_t* mesh = nullptr; const wchar_t* socket = nullptr; bool fitted = false; }; // fitted: made in place on the standing body, not at the socket
    const char* key;   // in the settings file; the place in the list is what is sent
    const char* title; // in the menu
    // The mesh that moves. If the character has no walk of its own, `skin` is the one that is seen: it follows the
    // bones of the same name of the other, which is hidden.
    const wchar_t* mesh;
    const wchar_t* skin;
    std::array<const wchar_t*, 2> materials; // instead of the mesh's own
    float scale;
    const wchar_t* clips; // where these are, unless they say so themselves:
    const wchar_t *idle, *walk, *fall, *attack, *die;
    float pace;       // cm/s at which the walk looks right
    float attackRate;
    std::array<Piece, 3> pieces;
};

#define QDP_JOSAMI L"/Game/Enemies/JosamiKnight_00/Josami24/"
#define QDP_AXE QDP_JOSAMI L"Animations/Axe/", L"JosamiKnight_Axe_Idle", L"JosamiKnight_Axe_Walk", L"JosamiKnight_Axe_Falling", L"JosamiKnight_Axe_Attack1", L"JosamiKnight_Axe_Die", 200, 1.6f
#define QDP_SWORD L"/Game/Enemies/UndeadKnight/Animations/", L"Knight_Undead_Idle", L"Knight_Undead_Walk", L"Knight_Undead_InAir", L"Knight_Undead_Attack", L"Knight_Undead_Death", 200, 1.6f
#define QDP_ALIVE L"/Game/Enemies/UndeadKnight/Animations/", L"/Game/NPCs/Knight/Knight_Idle_Standing", L"Knight_Undead_Walk", L"Knight_Undead_InAir", L"Knight_Undead_Attack", L"Knight_Undead_Death", 200, 1.6f
#define QDP_BONES L"/Game/Enemies/Boner_00/Animation/", L"Boner_CrossSwordIdle", L"Boner_CrossSwordRun", L"Boner_Jump", L"Boner_DoubleSwords_Attack", L"Boner_Die", 400, 1.6f
constexpr auto kJosami = QDP_JOSAMI L"JosamiKnight";
constexpr auto kKnight = L"/Game/NPCs/Knight/Knight_mesh";
constexpr Look::Piece kAxe{QDP_JOSAMI L"Equipment/Josami_Axe_SM", L"Weapon_R"};
constexpr Look::Piece kSword{L"/Game/Enemies/Boner_00/Equipment/ShinySword", L"Weapon_R"};

inline constexpr Look kLooks[] = {
    {"darkknight", "Dark Knight", kJosami, nullptr, {}, 1, QDP_AXE, {{{}, kAxe}}}, // its helmet goes by the player's number
    {"hero", "Hero", kJosami, L"/Game/Player/Assets/FPModel/Player2026/Player_FullChar_2026", {}, 1, QDP_AXE, {{kAxe}}},
    {"king", "King", kJosami, L"/Game/NPCs/King/King", {}, 1, QDP_AXE, {{{L"/Game/NPCs/King/King_Sword_00_SM", L"Weapon_R"}}}},
    {"knight", "Castle Knight", kKnight, nullptr, {}, 1, QDP_ALIVE, {{{L"/Game/NPCs/Knight/Helmet_00_SM", L"Helmet", true}, kSword}}},
    {"undead", "Undead Knight", kKnight, nullptr, {L"/Game/NPCs/Knight/Dead/Knight_Body_reanimated_MI", L"/Game/NPCs/Knight/Dead/Knight_head_reanimated_MI"}, 1, QDP_SWORD, {{{L"/Game/NPCs/Knight/Helmet_01_SM", L"Helmet", true}, kSword}}},
    {"raider", "Raider", kKnight, L"/Game/NPCs/Raider/Raider_Mesh", {}, 1, QDP_ALIVE, {{{L"/Game/NPCs/Raider/RaiderScimitar_Low", L"Weapon_R"}}}},
    {"scientist", "Scientist", kKnight, L"/Game/NPCs/Scientist/Scientist_Mesh", {}, 1, QDP_ALIVE, {{kSword}}},
    {"librarian", "Librarian", kKnight, L"/Game/NPCs/Librarian/Librarian_Mesh", {}, 1, QDP_ALIVE, {{kSword}}},
    {"chef", "Chef", kKnight, L"/Game/NPCs/Chef/Chef_Mesh", {}, 1, QDP_ALIVE, {{{L"/Game/NPCs/Chef/Cleaver_Low", L"Weapon_R"}}}},
    {"skeleton", "Skeleton", L"/Game/Enemies/Boner_00/Skeletons24/Boner_MediumArmor_Mesh", nullptr, {L"/Game/Enemies/Boner_00/Skeletons24/Gray/Boner_Gray_mediumArmor_MI"}, 1.15f, QDP_BONES,
        {{{L"/Game/Enemies/Boner_00/Skeletons24/Gray/Equipment/Boner_CurvedSword", L"Weapon_R"}, {L"/Game/Enemies/Boner_00/Skeletons24/Gray/Equipment/Boner_CurvedSword", L"Weapon_L"}}}},
    {"blackskeleton", "Black Skeleton", L"/Game/Enemies/Boner_00/Skeletons24/Boner_HeavyArmor_Mesh", nullptr, {L"/Game/Enemies/Boner_00/Skeletons24/Black/Boner_Black_HeavyArmor_MI"}, 1.15f, QDP_BONES,
        {{{L"/Game/Enemies/Boner_00/Skeletons24/Black/Equipment/Shotel_low", L"Weapon_R"}, {L"/Game/Enemies/Boner_00/Skeletons24/Black/Equipment/Shotel_low", L"Weapon_L"}}}},
    {"gargoyle", "Gargoyle", L"/Game/Enemies/Gargler_00/Gargler_Mesh", nullptr, {L"/Game/Enemies/Gargler_00/Gargoyle_00_MI1"}, 1.1f, L"/Game/Enemies/Gargler_00/Animations/", L"Gargler_Halberd_Idle", L"Gargler_Halberd_Walk", L"Gargler_Halberd_Jump", L"Gargler_Halberd_Attack_Slash", L"Gargler_Die", 200, 1.6f,
        {{{L"/Game/Enemies/Gargler_00/Equipment/Halberd_low", L"Weapon_R"}}}},
    {"lord", "Dark Lord", L"/Game/Enemies/JosamiLord/JosamiLord", nullptr, {}, 1, L"/Game/Enemies/JosamiLord/Animations/", L"JosamiLord_Idle", L"JosamiLord_Walk", L"JosamiLord_BigJump", L"JosamiLord_Slash_Left", L"JosamiLord_Die", 200, 1.6f,
        {{{L"/Game/Enemies/JosamiLord/DragonLord/DragonRiderGS_SM", L"Hand_Tool_r"}}}},
    {"bonemachine", "Bone Machine", L"/Game/Enemies/BoneMachine/BoneMachine", nullptr, {}, 1, L"/Game/Enemies/BoneMachine/Animations/", L"BoneMachine_Idle", L"BoneMachine_Walk", L"BoneMachine_Idle", L"BoneMachine_Attack_Slash", L"BoneMachine_Die", 200, 1.6f, {}},
    {"mechaknight", "Mecha Knight", L"/Game/Enemies/MechaKnight/MechaKnight", nullptr, {}, 0.8f, L"/Game/Enemies/MechaKnight/Animations/", L"MechaKnight_Idle_Axe", L"MechaKnight_Walk_Axe", L"MechaKnight_Idle_Axe", L"MechaKnight_Attack_Axe_Slash", L"MechaKnight_Die", 200, 1.6f,
        {{{L"/Game/Enemies/MechaKnight/Equipment/MechaKnight_Axe_Low", L"Weapon_R"}, {L"/Game/Enemies/MechaKnight/Equipment/MechaKnight_Axe_Low", L"Weapon_L"}}}},
    {"fishman", "Fishman", L"/Game/Enemies/FishManer_00/Fishmaner_New_Mesh", nullptr, {}, 1, L"/Game/Enemies/FishManer_00/Animation/", L"FishManer_Idle", L"FishManer_Run", L"FishManer_Fall", L"FishManer_Bite_Attack", L"FishManer_Die", 300, 1.6f, {}},
};
constexpr int kLookCount = static_cast<int>(sizeof(kLooks) / sizeof(kLooks[0]));
inline int lookOf(std::string_view key) { for (int i = 0; i < kLookCount; ++i) if (key == kLooks[i].key) return i; return 0; }
#undef QDP_JOSAMI
#undef QDP_AXE
#undef QDP_SWORD
#undef QDP_ALIVE
#undef QDP_BONES
} // namespace qdp
