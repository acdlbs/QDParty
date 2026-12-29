// For each function address, decompile every function that calls it into <outfile>,
// and print the float/double values at the given data addresses.
// Args: <outfile> <funcaddr+funcaddr+...> [<f:addr>|<d:addr> ...]  ('+' because .bat splits on commas)
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.util.*;

public class Callers extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        DecompInterface decomp = new DecompInterface();
        decomp.openProgram(currentProgram);
        try (PrintWriter pw = new PrintWriter(new File(args[0]), "UTF-8")) {
            for (int i = 2; i < args.length; i++) {
                String[] kv = args[i].split(":");
                var a = toAddr(kv[1]);
                String v = kv[0].equals("d") ? Double.toString(Double.longBitsToDouble(getLong(a)))
                                             : Float.toString(Float.intBitsToFloat(getInt(a)));
                pw.printf("// %s %s = %s%n", kv[0], kv[1], v);
                println(kv[1] + " = " + v);
            }
            for (String fa : args[1].split("[,+]")) {
                Function target = getFunctionAt(toAddr(fa));
                Set<Function> callers = new LinkedHashSet<>();
                for (Reference r : getReferencesTo(target.getEntryPoint())) {
                    Function f = getFunctionContaining(r.getFromAddress());
                    if (f != null) callers.add(f);
                    pw.printf("// ref to %s from %s (%s)%n", fa, r.getFromAddress(), f == null ? "?" : f.getName());
                }
                println(fa + ": " + callers.size() + " callers");
                for (Function f : callers) {
                    pw.printf("// ===== caller of %s: %s @ %s (size %d)%n", fa, f.getName(), f.getEntryPoint(), f.getBody().getNumAddresses());
                    DecompileResults res = decomp.decompileFunction(f, 120, monitor);
                    pw.println(res.decompileCompleted() ? res.getDecompiledFunction().getC() : "// decompile failed");
                }
            }
        }
        decomp.dispose();
    }
}
