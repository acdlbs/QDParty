// Decompile functions at the given addresses, plus the functions they call (depth levels deep),
// into <outfile>. Args: <outfile> <depth> <hexaddr> [<hexaddr> ...]
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.address.*;
import java.io.*;
import java.util.*;

public class DecompAt extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        int depth = Integer.parseInt(args[1]);
        DecompInterface decomp = new DecompInterface();
        decomp.openProgram(currentProgram);

        Set<Function> done = new LinkedHashSet<>();
        List<Function> level = new ArrayList<>();
        for (int i = 2; i < args.length; i++) {
            Function f = getFunctionAt(toAddr(args[i]));
            if (f == null) f = getFunctionContaining(toAddr(args[i]));
            if (f != null) level.add(f);
        }
        try (PrintWriter pw = new PrintWriter(new File(args[0]), "UTF-8")) {
            for (int d = 0; d <= depth && !level.isEmpty(); d++) {
                List<Function> next = new ArrayList<>();
                for (Function f : level) {
                    if (!done.add(f) || f.isThunk() || f.isExternal()) continue;
                    pw.printf("// ===== depth %d: %s @ %s (size %d)%n", d, f.getName(), f.getEntryPoint(), f.getBody().getNumAddresses());
                    DecompileResults res = decomp.decompileFunction(f, 120, monitor);
                    pw.println(res.decompileCompleted() ? res.getDecompiledFunction().getC() : "// decompile failed: " + res.getErrorMessage());
                    pw.println();
                    next.addAll(f.getCalledFunctions(monitor));
                }
                level = next;
            }
        }
        decomp.dispose();
        println("decompiled " + done.size() + " functions");
    }
}
