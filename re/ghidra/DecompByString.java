// Find strings containing each keyword, follow references to the functions that use them,
// and write those functions' decompiled C to <outdir>/<keyword>.c.
// Args: <outdir> <keyword> [<keyword> ...]
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.data.StringDataInstance;
import ghidra.program.model.symbol.*;
import ghidra.program.model.address.*;
import java.io.*;
import java.util.*;

public class DecompByString extends GhidraScript {
    @Override
    public void run() throws Exception {
        String[] args = getScriptArgs();
        File outDir = new File(args[0]);
        outDir.mkdirs();

        DecompInterface decomp = new DecompInterface();
        decomp.openProgram(currentProgram);
        Listing listing = currentProgram.getListing();
        ReferenceManager refs = currentProgram.getReferenceManager();

        for (int k = 1; k < args.length; k++) {
            String key = args[k];
            Map<Function, List<String>> funcs = new LinkedHashMap<>();
            DataIterator it = listing.getDefinedData(true);
            while (it.hasNext()) {
                Data d = it.next();
                if (!StringDataInstance.isString(d)) continue;
                String s = StringDataInstance.getStringDataInstance(d).getStringValue();
                if (s == null || !s.contains(key)) continue;
                for (Reference r : refs.getReferencesTo(d.getAddress())) {
                    Function f = getFunctionContaining(r.getFromAddress());
                    if (f == null) continue;
                    funcs.computeIfAbsent(f, x -> new ArrayList<>()).add(s);
                }
            }
            String safe = key.replaceAll("[^A-Za-z0-9_]", "_");
            try (PrintWriter pw = new PrintWriter(new File(outDir, safe + ".c"), "UTF-8")) {
                pw.printf("// keyword '%s': %d functions%n%n", key, funcs.size());
                for (Map.Entry<Function, List<String>> e : funcs.entrySet()) {
                    Function f = e.getKey();
                    pw.printf("// ===== %s @ %s (size %d)%n", f.getName(), f.getEntryPoint(), f.getBody().getNumAddresses());
                    for (String s : new LinkedHashSet<>(e.getValue())) pw.printf("//   uses: \"%s\"%n", s.replace("\n", "\\n"));
                    DecompileResults res = decomp.decompileFunction(f, 120, monitor);
                    pw.println(res.decompileCompleted() ? res.getDecompiledFunction().getC() : "// decompile failed: " + res.getErrorMessage());
                    pw.println();
                }
            }
            println(String.format("%s: %d functions", key, funcs.size()));
        }
        decomp.dispose();
    }
}
