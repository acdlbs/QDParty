-- Minimal stand-in for the UE4SS Lua API, enough to run QDTargetFix's logic outside the game.
-- Objects are tables with a __mock metatable; `type` is patched so the mod sees them as userdata.
local M = { hooks = {}, keys = {}, loops = {}, log = {}, objects = {} }

local realtype = type
type = function(v)
    local mt = getmetatable(v)
    if realtype(v) == "table" and mt and mt.__mock then return "userdata" end
    return realtype(v)
end

local nextAddr = 0x1000
local Object = {}
Object.__mock = true
Object.__index = function(self, k)
    local method = rawget(Object, k)
    if method then return method end
    local props = rawget(self, "_props")
    if props[k] ~= nil then return props[k] end
    error("no property " .. tostring(k) .. " on " .. rawget(self, "_name"))
end
function Object.IsValid(self) return not rawget(self, "_dead") end
function Object.GetFullName(self) return rawget(self, "_name") end
function Object.GetAddress(self) return rawget(self, "_addr") end
function Object.GetClass(self) return rawget(self, "_class") end
function Object.GetOuter(self) return rawget(self, "_outer") end
function Object.GetFName(self)
    local n = rawget(self, "_short")
    return { ToString = function() return n end }
end
function Object.IsA(self, C)
    local c = rawget(self, "_class")
    while c do
        if c == C then return true end
        c = rawget(c, "_super")
    end
    return false
end
function Object.K2_GetActorLocation(self)
    local p = rawget(self, "_loc") or { 0, 0, 0 }
    return { X = p[1], Y = p[2], Z = p[3] }
end

function M.Obj(short, cls, props, opts)
    opts = opts or {}
    nextAddr = nextAddr + 0x10
    local o = setmetatable({ _short = short, _name = short .. "_" .. nextAddr, _addr = nextAddr,
        _class = cls, _props = props or {}, _outer = opts.outer, _loc = opts.loc, _super = opts.super }, Object)
    return o
end
function M.Class(path, super)
    local short = path:match("%.([^.]+)$")
    local c = M.Obj(short, nil, {}, { super = super })
    rawset(c, "_name", path)
    M.objects[path] = c
    return c
end

-- RemoteUnrealParam stand-in
function M.Param(v) return { get = function() return v end } end

-- Globals the mod uses
local realprint = print
function print(s) table.insert(M.log, (s:gsub("\n$", ""))) end
M.realprint = realprint
function StaticFindObject(path) return M.objects[path] end
function RegisterHook(name, pre, post) M.hooks[name] = post end
function RegisterKeyBind(key, a, b) M.keys[key] = b or a end
function LoopAsync(ms, fn) table.insert(M.loops, fn) end
function ExecuteInGameThread(fn) fn() end
function FindAllOf(short)
    local out = {}
    for _, o in ipairs(M.all or {}) do if rawget(rawget(o, "_class"), "_short") == short then table.insert(out, o) end end
    return #out > 0 and out or nil
end
Key = setmetatable({}, { __index = function(_, k) return k end })

return M
