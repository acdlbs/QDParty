"""Run a Lua file with lupa, with an instruction budget so infinite loops abort with a traceback."""
import sys, lupa
L = lupa.LuaRuntime()
run = L.eval(r'''function(file, budget)
  debug.sethook(function() error("instruction budget exceeded", 2) end, "", budget)
  local ok, err = xpcall(dofile, debug.traceback, file)
  debug.sethook()
  return tostring(ok) .. "  " .. tostring(err)
end''')
print(run(sys.argv[1], int(sys.argv[2]) if len(sys.argv) > 2 else 50_000_000))
