-- QDTargetFix: make enemy projectiles aim at the player their enemy is actually fighting.
--
-- Why: many enemy projectile Blueprints (Queen orbs/lasers, Sipeha homing orb, Witch Boner,
-- dragon breath, Necronomicon homing shot, ground waves, ...) call GetPlayerPawn(0) or
-- GetPlayerCharacter(0) from the projectile itself. QDCoop 0.23+ redirects those calls to the
-- enemy's TargetPlayer, but only when it can walk from the calling object to the enemy through
-- the properties Pawn / ActorOwner / AIOwner. A projectile reaches its enemy through the
-- standard actor Owner / Instigator instead, so it gets the host: on the host the shot goes for
-- player 1, and on a joined player's screen the local copy homes on that player instead.
--
-- This mod hooks the same two engine functions and, when the calling object is something that
-- belongs to an enemy (found through Owner / Instigator / Outer), replaces the answer with that
-- enemy's TargetPlayer. Calls from enemies themselves are left to QDCoop.
--
-- Status: written from static analysis only, NOT tested in game yet. It logs what it does
-- (UE4SS.log, lines starting with [QDTargetFix]) so a test session tells us whether it works.
--
-- Keys: F9 = dump nearby enemies' targets, F10 = toggle the fix on/off, F11 = print stats now.

local Config = {
    Enabled = true,            -- F10 toggles at runtime
    MaxHops = 4,               -- how far to walk Owner / Instigator / Outer looking for an enemy
    StatsIntervalMs = 60000,   -- how often to print the per-class summary (0 = only on F11)
    DumpRadius = 8000,         -- F9: enemies within this distance of your character (100 = 1 m)
    DumpMax = 25,
}

local LOG = "[QDTargetFix] "
local function Log(fmt, ...) print(LOG .. string.format(fmt, ...) .. "\n") end

local function Valid(Obj)
    return type(Obj) == "userdata" and Obj.IsValid ~= nil and Obj:IsValid()
end
local function Name(Obj) if Valid(Obj) then return Obj:GetFullName() end return "None" end
local function ClassName(Obj)
    if not Valid(Obj) then return "None" end
    return Obj:GetClass():GetFName():ToString()
end

-- Reading a property an object doesn't have can raise; treat that as "not there".
local function Prop(Obj, Key)
    local ok, Value = pcall(function() return Obj[Key] end)
    if ok and Valid(Value) then return Value end
    return nil
end
local function HasProp(Obj, Key)
    local ok, Value = pcall(function() return Obj[Key] end)
    return ok and Value ~= nil
end

-- Class lookups by path. Blueprint classes only exist once loaded, so a miss is retried at most
-- every few seconds instead of on every call.
local Classes, Misses = {}, {}
local function Class(Path)
    local C = Classes[Path]
    if C ~= nil and C:IsValid() then return C end
    local Now = os.clock()
    if Misses[Path] and Now - Misses[Path] < 5 then return nil end
    C = StaticFindObject(Path)
    if C ~= nil and C:IsValid() then Classes[Path], Misses[Path] = C, nil return C end
    Misses[Path] = Now
    return nil
end
local function IsA(Obj, Path)
    local C = Class(Path)
    return C ~= nil and Obj:IsA(C)
end

local ENEMY_CLASSES = {
    "/Game/Enemies/EnemyBase.EnemyBase_C",
    "/Script/QueensDomain.FS_EnemyCharacterBase",
}
-- Whether objects of a class are enemies never changes, so it is worked out once per class.
local EnemyByClass = {}
local function IsEnemy(Obj)
    local Key = Obj:GetClass():GetAddress()
    local Known = EnemyByClass[Key]
    if Known ~= nil then return Known end
    local Result = false
    for _, Path in ipairs(ENEMY_CLASSES) do
        if IsA(Obj, Path) then Result = true break end
    end
    -- Enemy classes outside those bases still carry the game's TargetPlayer and bAggrod.
    if not Result then Result = HasProp(Obj, "TargetPlayer") and HasProp(Obj, "bAggrod") end
    EnemyByClass[Key] = Result
    return Result
end

-- Per-class statistics, so a test session shows which callers were redirected and which
-- couldn't be traced back to an enemy.
local Stats = {}
local function Stat(Cls, Key)
    local S = Stats[Cls]
    if S == nil then
        S = { calls = 0, enemyDirect = 0, viaOwner = 0, viaInstigator = 0, viaOuter = 0,
              noEnemy = 0, noTarget = 0, overridden = 0 }
        Stats[Cls] = S
    end
    S[Key] = S[Key] + 1
end

-- Walk from the calling object to the enemy it belongs to. Returns enemy, route.
local function FindOwningEnemy(Start)
    local Obj, Route = Start, nil
    for _ = 1, Config.MaxHops do
        local Next, How = Prop(Obj, "Owner"), "viaOwner"
        if Next == nil then Next, How = Prop(Obj, "Instigator"), "viaInstigator" end
        if Next == nil then
            local ok, Outer = pcall(function() return Obj:GetOuter() end)
            if ok and Valid(Outer) and not IsA(Outer, "/Script/Engine.Level") then
                Next, How = Outer, "viaOuter"
            end
        end
        if Next == nil or Next:GetAddress() == Obj:GetAddress() then return nil, nil end
        Route = Route or How
        Obj = Next
        -- An AI controller possesses the enemy pawn: step to its pawn.
        if IsA(Obj, "/Script/AIModule.AIController") then
            local P = Prop(Obj, "Pawn")
            if P ~= nil then Obj = P end
        end
        if IsEnemy(Obj) then return Obj, Route end
    end
    return nil, nil
end

local function Redirect(WorldContextParam, PlayerIndexParam, WantCharacter)
    if not Config.Enabled then return nil end
    local okIdx, Index = pcall(function() return PlayerIndexParam:get() end)
    if not okIdx or Index ~= 0 then return nil end
    local okCtx, Caller = pcall(function() return WorldContextParam:get() end)
    if not okCtx or not Valid(Caller) then return nil end

    local Cls = ClassName(Caller)
    Stat(Cls, "calls")
    if IsEnemy(Caller) then Stat(Cls, "enemyDirect") return nil end -- QDCoop's own redirect covers this

    local Enemy, Route = FindOwningEnemy(Caller)
    if Enemy == nil then Stat(Cls, "noEnemy") return nil end
    Stat(Cls, Route)

    local Target = Prop(Enemy, "TargetPlayer")
    if Target == nil or not IsA(Target, WantCharacter and "/Script/Engine.Character" or "/Script/Engine.Pawn") then
        Stat(Cls, "noTarget")
        return nil
    end
    Stat(Cls, "overridden")
    return Target
end

-- Post-hooks: the engine (and QDCoop) have produced the answer; returning an object replaces it.
local SelfTest = { armed = false, marker = nil, override = nil }

local function PostHook(WantCharacter)
    return function(Context, WorldContextObject, PlayerIndex)
        if SelfTest.armed then
            local ok, Caller = pcall(function() return WorldContextObject:get() end)
            if ok and Valid(Caller) and Caller:GetAddress() == SelfTest.marker then
                return SelfTest.override
            end
        end
        return Redirect(WorldContextObject, PlayerIndex, WantCharacter)
    end
end

for _, H in ipairs({ { "/Script/Engine.GameplayStatics:GetPlayerPawn", false },
                     { "/Script/Engine.GameplayStatics:GetPlayerCharacter", true } }) do
    local ok, Err = pcall(function() RegisterHook(H[1], function() end, PostHook(H[2])) end)
    Log("hook %s: %s", H[1], ok and "installed" or ("FAILED: " .. tostring(Err)))
end

-- Check that a post-hook can replace a native function's return value: ask for player index 7
-- (nobody) with a marker object as world context; the hook answers with the local pawn.
-- Returns true once it has run (passed or failed), false to try again later.
local function RunSelfTest()
    local UEHelpers = require("UEHelpers")
    local PC = UEHelpers.GetPlayerController()
    if not Valid(PC) or not Valid(PC.Pawn) then return false end
    local Marker = UEHelpers.GetWorldSettings()
    if not Valid(Marker) then return false end
    SelfTest.marker, SelfTest.override, SelfTest.armed = Marker:GetAddress(), PC.Pawn, true
    local Result = UEHelpers.GetGameplayStatics():GetPlayerPawn(Marker, 7)
    SelfTest.armed = false
    if Valid(Result) and Result:GetAddress() == PC.Pawn:GetAddress() then
        Log("self-test PASSED: a post-hook can replace GetPlayerPawn's answer")
    else
        Log("self-test FAILED: the answer was not replaced (got %s); the fix cannot work this way", Name(Result))
    end
    return true
end

local function PrintStats()
    local Rows = {}
    for Cls, S in pairs(Stats) do table.insert(Rows, { Cls, S }) end
    table.sort(Rows, function(A, B) return A[2].calls > B[2].calls end)
    Log("---- GetPlayerPawn/GetPlayerCharacter(0) calls by calling class (fix %s) ----", Config.Enabled and "ON" or "OFF")
    for i, R in ipairs(Rows) do
        if i > 30 then break end
        local S = R[2]
        Log("%-48s calls %6d | enemy %5d | owner %5d inst %5d outer %5d | none %5d | no target %5d | redirected %5d",
            R[1], S.calls, S.enemyDirect, S.viaOwner, S.viaInstigator, S.viaOuter, S.noEnemy, S.noTarget, S.overridden)
    end
end

local function Distance(A, B)
    local ok, D = pcall(function()
        local P, Q = A:K2_GetActorLocation(), B:K2_GetActorLocation()
        local X, Y, Z = P.X - Q.X, P.Y - Q.Y, P.Z - Q.Z
        return math.sqrt(X * X + Y * Y + Z * Z)
    end)
    return ok and D or -1
end

-- F9: which player each nearby enemy is after, as this game sees it.
local function DumpEnemies()
    local UEHelpers = require("UEHelpers")
    local PC = UEHelpers.GetPlayerController()
    local Me = Valid(PC) and PC.Pawn or nil
    if not Valid(Me) then Log("dump: no local pawn") return end
    local Seen, Rows = {}, {}
    for _, ShortName in ipairs({ "EnemyBase_C", "FS_EnemyCharacterBase" }) do
        for _, E in ipairs(FindAllOf(ShortName) or {}) do
            if Valid(E) and not Seen[E:GetAddress()] then
                Seen[E:GetAddress()] = true
                local D = Distance(Me, E)
                if D >= 0 and D <= Config.DumpRadius then table.insert(Rows, { E, D }) end
            end
        end
    end
    table.sort(Rows, function(A, B) return A[2] < B[2] end)
    Log("---- %d enemies within %d of %s ----", #Rows, Config.DumpRadius, ClassName(Me))
    for i, R in ipairs(Rows) do
        if i > Config.DumpMax then break end
        local E, T = R[1], Prop(R[1], "TargetPlayer")
        local okA, Aggro = pcall(function() return E.bAggrod end)
        Log("%-40s dist %6.0f aggro %-5s target %-34s target dist %6.0f%s",
            ClassName(E), R[2], tostring(okA and Aggro), T and ClassName(T) or "None",
            T and Distance(E, T) or -1, (T and T:GetAddress() == Me:GetAddress()) and " (you)" or "")
    end
end

RegisterKeyBind(Key.F9, function() ExecuteInGameThread(DumpEnemies) end)
RegisterKeyBind(Key.F10, function()
    Config.Enabled = not Config.Enabled
    Log("fix %s", Config.Enabled and "ON" or "OFF")
end)
RegisterKeyBind(Key.F11, PrintStats)

-- Self-test once a level with a player character is loaded; check every 5 s until then.
-- (ExecuteInGameThread runs later, so the result comes back through SelfTestDone.)
local SelfTestDone = false
LoopAsync(5000, function()
    if SelfTestDone then return true end
    ExecuteInGameThread(function()
        if not SelfTestDone then SelfTestDone = RunSelfTest() end
    end)
    return false
end)

if Config.StatsIntervalMs > 0 then
    LoopAsync(Config.StatsIntervalMs, function()
        if next(Stats) ~= nil then PrintStats() end
        return false
    end)
end

Log("loaded (fix %s). F9 dump enemy targets, F10 toggle fix, F11 stats", Config.Enabled and "ON" or "OFF")
