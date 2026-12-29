-- Runs QDTargetFix against the UE4SS stand-in and checks each case. Prints PASS/FAIL lines.
-- Run with any Lua 5.4+: lua tests/test_qdtargetfix.lua   (from the repo root)
package.path = "tests/?.lua;" .. package.path
local M = require("mock_ue4ss")
local out = M.realprint

-- Class hierarchy, as far as the mod looks at it
local CObject    = M.Class("/Script/CoreUObject.Object")
local CActor     = M.Class("/Script/Engine.Actor", CObject)
local CLevel     = M.Class("/Script/Engine.Level", CObject)
local CPawn      = M.Class("/Script/Engine.Pawn", CActor)
local CCharacter = M.Class("/Script/Engine.Character", CPawn)
local CAI        = M.Class("/Script/AIModule.AIController", CActor)
local CEnemyNat  = M.Class("/Script/QueensDomain.FS_EnemyCharacterBase", CCharacter)
local CEnemyBP   = M.Class("/Game/Enemies/EnemyBase.EnemyBase_C", CEnemyNat)
local CPlayer    = M.Class("/Game/Player/FS_PlayerChar.FS_PlayerChar_C", CCharacter)
local CProj      = M.Class("/Game/Enemies/Queen/Queen_Orb_Projectile.Queen_Orb_Projectile_C", CActor)
local CAnim      = M.Class("/Script/Engine.AnimInstance", CObject)
local CMesh      = M.Class("/Script/Engine.SkeletalMeshComponent", CObject)
local CWorldSet  = M.Class("/Script/Engine.WorldSettings", CActor)
local CStatics   = M.Class("/Script/Engine.GameplayStatics", CObject)
local CPC        = M.Class("/Script/Engine.PlayerController", CActor)
local CPlainPawn = M.Class("/Script/Engine.DefaultPawn", CPawn)

local Level = M.Obj("PersistentLevel", CLevel)
local Host  = M.Obj("FS_PlayerChar_C", CPlayer, {}, { loc = { 0, 0, 0 }, outer = Level })
local P2    = M.Obj("FS_PlayerChar_C", CPlayer, {}, { loc = { 1000, 0, 0 }, outer = Level })
local Enemy = M.Obj("EnemyBase_C", CEnemyBP, { TargetPlayer = P2, bAggrod = true }, { loc = { 500, 0, 0 }, outer = Level })
local Enemy2 = M.Obj("EnemyBase_C", CEnemyBP, { TargetPlayer = Host, bAggrod = false }, { loc = { 300, 0, 0 }, outer = Level })
local WorldSettings = M.Obj("WorldSettings", CWorldSet, {}, { outer = Level })
local PC = M.Obj("PlayerController", CPC, { Pawn = Host }, { outer = Level })
M.all = { Host, P2, Enemy, Enemy2 }

package.preload["UEHelpers"] = function()
    return {
        GetPlayerController = function() return PC end,
        GetWorldSettings = function() return WorldSettings end,
        GetGameplayStatics = function()
            return { GetPlayerPawn = function(_, Ctx, Index)
                local original = (Index == 0) and Host or nil
                local r = M.hooks["/Script/Engine.GameplayStatics:GetPlayerPawn"](nil, M.Param(Ctx), M.Param(Index))
                if r ~= nil then return r end
                return original
            end }
        end,
    }
end

dofile("mods/QDTargetFix/Scripts/main.lua")

local fails = 0
local function check(name, got, want)
    local ok = got == want
    if not ok then fails = fails + 1 end
    out(string.format("%s %s", ok and "PASS" or "FAIL", name) .. (ok and "" or
        string.format("  (got %s, want %s)", got and rawget(got, "_name") or "nil", want and rawget(want, "_name") or "nil")))
end
local Pawn = M.hooks["/Script/Engine.GameplayStatics:GetPlayerPawn"]
local Char = M.hooks["/Script/Engine.GameplayStatics:GetPlayerCharacter"]
local function ask(hook, ctx, idx) return hook(nil, M.Param(ctx), M.Param(idx or 0)) end

-- Cases
check("hooks installed", Pawn ~= nil and Char ~= nil, true)
check("projectile with Owner -> enemy's target",
    ask(Pawn, M.Obj("Queen_Orb_Projectile_C", CProj, { Owner = Enemy }, { outer = Level })), P2)
check("projectile with only Instigator -> enemy's target",
    ask(Pawn, M.Obj("Queen_Orb_Projectile_C", CProj, { Instigator = Enemy }, { outer = Level })), P2)
check("projectile owned by enemy's AI controller -> enemy's target",
    ask(Pawn, M.Obj("Queen_Orb_Projectile_C", CProj, { Owner = M.Obj("AIController", CAI, { Pawn = Enemy }, { outer = Level }) }, { outer = Level })), P2)
check("projectile with no owner -> left alone",
    ask(Pawn, M.Obj("Queen_Orb_Projectile_C", CProj, {}, { outer = Level })), nil)
check("enemy asking directly -> left to QDCoop", ask(Pawn, Enemy), nil)
check("player index 1 -> left alone",
    ask(Pawn, M.Obj("Queen_Orb_Projectile_C", CProj, { Owner = Enemy }, { outer = Level }), 1), nil)
check("anim instance inside enemy mesh -> enemy's target (via Outer)",
    ask(Pawn, M.Obj("AnimInstance", CAnim, {}, { outer = M.Obj("Mesh", CMesh, {}, { outer = Enemy }) })), P2)
local PawnTargetEnemy = M.Obj("EnemyBase_C", CEnemyBP, { TargetPlayer = M.Obj("DefaultPawn", CPlainPawn, {}, { outer = Level }), bAggrod = true }, { outer = Level })
check("GetPlayerCharacter with a non-Character target -> left alone",
    ask(Char, M.Obj("Queen_Orb_Projectile_C", CProj, { Owner = PawnTargetEnemy }, { outer = Level })), nil)
check("GetPlayerCharacter with Character target -> enemy's target",
    ask(Char, M.Obj("Queen_Orb_Projectile_C", CProj, { Owner = Enemy }, { outer = Level })), P2)
local NoTarget = M.Obj("EnemyBase_C", CEnemyBP, { bAggrod = false }, { outer = Level })
check("enemy without a target -> left alone",
    ask(Pawn, M.Obj("Queen_Orb_Projectile_C", CProj, { Owner = NoTarget }, { outer = Level })), nil)
local Dead = M.Obj("Queen_Orb_Projectile_C", CProj, { Owner = Enemy }, { outer = Level }); rawset(Dead, "_dead", true)
check("invalid caller -> left alone", ask(Pawn, Dead), nil)
local Loop = M.Obj("Weird", CActor, {}, {}); rawget(Loop, "_props").Owner = Loop
check("self-owning actor -> no infinite loop", ask(Pawn, Loop), nil)

-- F10 toggles the fix off and on
M.keys["F10"]()
check("fix off -> left alone", ask(Pawn, M.Obj("Queen_Orb_Projectile_C", CProj, { Owner = Enemy }, { outer = Level })), nil)
M.keys["F10"]()
check("fix back on -> enemy's target", ask(Pawn, M.Obj("Queen_Orb_Projectile_C", CProj, { Owner = Enemy }, { outer = Level })), P2)

-- Self-test loop, F9 dump and F11 stats must run without errors
for _ = 1, 2 do for _, fn in ipairs(M.loops) do fn() end end
M.keys["F9"](); M.keys["F11"]()
local function logged(pattern)
    for _, l in ipairs(M.log) do if l:find(pattern) then return true end end
    return false
end
check("self-test reports PASSED", logged("self%-test PASSED"), true)
check("F9 dump lists enemies", logged("enemies within"), true)
check("F9 dump marks the enemy targeting you", logged("%(you%)"), true)
check("F11 stats printed", logged("calls by calling class"), true)

out(string.rep("-", 40))
for _, l in ipairs(M.log) do if l:find("%-%-%-%-") or l:find("dist") or l:find("calls ") then out("  log: " .. l) end end
out(fails == 0 and "ALL PASSED" or (fails .. " FAILED"))
if fails > 0 then os.exit(1) end
