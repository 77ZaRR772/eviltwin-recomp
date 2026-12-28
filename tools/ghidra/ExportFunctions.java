// Exports a function index (CSV) and decompiled C for one program.
// Usage: analyzeHeadless <projdir> <proj> -import <binary> -scriptPath tools/ghidra
//        -postScript ExportFunctions.java <output directory>
// @category EvilTwin
import ghidra.app.decompiler.DecompInterface;
import ghidra.app.decompiler.DecompileResults;
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.Address;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.Reference;
import java.io.File;
import java.io.PrintWriter;
import java.nio.charset.StandardCharsets;

public class ExportFunctions extends GhidraScript {
    @Override
    public void run() throws Exception {
        File out = new File(getScriptArgs()[0]);
        out.mkdirs();
        String base = currentProgram.getName();
        DecompInterface decompiler = new DecompInterface();
        decompiler.openProgram(currentProgram);
        try (PrintWriter csv = new PrintWriter(new File(out, base + ".functions.csv"), StandardCharsets.UTF_8);
             PrintWriter c = new PrintWriter(new File(out, base + ".decompiled.c"), StandardCharsets.UTF_8)) {
            csv.println("address,name,size,callers,callees,strings");
            for (Function f : currentProgram.getFunctionManager().getFunctions(true)) {
                if (monitor.isCancelled()) break;
                StringBuilder strings = new StringBuilder();
                for (Instruction i : currentProgram.getListing().getInstructions(f.getBody(), true))
                    for (Reference r : i.getReferencesFrom()) {
                        Data d = getDataAt(r.getToAddress());
                        if (d != null && d.hasStringValue() && strings.length() < 400)
                            strings.append(d.getValue()).append(" | ");
                    }
                String quoted = strings.toString().replace("\"", "'").replace("\n", " ").replace("\r", " ");
                csv.printf("0x%s,\"%s\",%d,%d,%d,\"%s\"%n", f.getEntryPoint(), f.getName(true),
                    f.getBody().getNumAddresses(), f.getCallingFunctions(monitor).size(),
                    f.getCalledFunctions(monitor).size(), quoted);
                DecompileResults r = decompiler.decompileFunction(f, 60, monitor);
                c.printf("// ==== 0x%s %s%n", f.getEntryPoint(), f.getName(true));
                c.println(r.decompileCompleted() ? r.getDecompiledFunction().getC()
                                                 : "// decompile failed: " + r.getErrorMessage());
            }
        }
        decompiler.dispose();
    }
}
