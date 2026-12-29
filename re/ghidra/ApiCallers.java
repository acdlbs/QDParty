// For each named external (imported) function, list call sites and decompile each calling function once.
// Args: <outfile> <ApiName> [<ApiName> ...]   (names match the end of the external symbol, case-sensitive)
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import ghidra.program.model.address.*;
import java.io.*;
import java.util.*;

public class ApiCallers extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        DecompInterface decomp = new DecompInterface();
        decomp.openProgram(currentProgram);
        SymbolTable st = currentProgram.getSymbolTable();
        Set<Function> decompiled = new HashSet<>();
        try (PrintWriter pw = new PrintWriter(new File(args[0]), "UTF-8")) {
            for (int i = 1; i < args.length; i++) {
                String api = args[i];
                Set<Address> targets = new LinkedHashSet<>();
                for (Symbol s : st.getExternalSymbols()) {
                    if (!s.getName().equals(api)) continue;
                    targets.add(s.getAddress());
                    for (Reference r : getReferencesTo(s.getAddress())) {
                        targets.add(r.getFromAddress()); // IAT slot
                        Function thunk = getFunctionContaining(r.getFromAddress());
                        if (thunk != null && thunk.isThunk()) targets.add(thunk.getEntryPoint());
                    }
                }
                Map<Function, List<Address>> callers = new LinkedHashMap<>();
                for (Address t : targets) {
                    for (Reference r : getReferencesTo(t)) {
                        Function f = getFunctionContaining(r.getFromAddress());
                        if (f == null || f.isThunk()) continue;
                        callers.computeIfAbsent(f, x -> new ArrayList<>()).add(r.getFromAddress());
                    }
                }
                pw.printf("//////// %s: %d calling functions%n", api, callers.size());
                println(api + ": " + callers.size() + " callers");
                for (Map.Entry<Function, List<Address>> e : callers.entrySet()) {
                    Function f = e.getKey();
                    pw.printf("// %s called from %s @ %s at %s%n", api, f.getName(), f.getEntryPoint(), e.getValue());
                    if (!decompiled.add(f)) { pw.println("// (decompiled above)"); continue; }
                    DecompileResults res = decomp.decompileFunction(f, 120, monitor);
                    pw.println(res.decompileCompleted() ? res.getDecompiledFunction().getC() : "// decompile failed");
                }
            }
        }
        decomp.dispose();
    }
}
