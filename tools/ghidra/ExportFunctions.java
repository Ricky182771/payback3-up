// ExportFunctions.java — script headless de Ghidra que vuelca las funciones a JSON.
//
// Uso (ver scripts/run_ghidra_export.sh):
//   analyzeHeadless <proj_dir> <proj_name> -process libpayback3.so -noanalysis -readOnly \
//       -scriptPath tools/ghidra -postScript ExportFunctions.java generated/functions.json
//
// Todas las direcciones se escriben como direcciones virtuales del ELF (Ghidra carga los .so
// con image base 0x100000; aquí se resta para que coincidan con readelf/objdump).
//
// Por cada función:
//   entry, name (cualificado), export_name (símbolo .dynsym original o null),
//   name_source ("export" | "assert" | "plt" | "thunk" | "default" | "other"),
//   ranges   [[inicio, fin_exclusivo], ...]   (el cuerpo puede no ser contiguo),
//   thunk_of nombre del import si es un stub PLT,
//   switches [{ "br": dir, "targets": [..] }]  switch tables que Ghidra resolvió,
//   indirect_jumps [dir, ...]  br sin tabla conocida (llamadas de cola por puntero),
//   calls    [{ "from": dir, "to": dir | null, "import": nombre | null, "indirect": bool }]
import ghidra.app.script.GhidraScript;
import ghidra.program.model.address.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.symbol.*;
import java.io.*;
import java.util.*;

public class ExportFunctions extends GhidraScript {
    long base;  // image base de Ghidra

    String hex(Address a) { return "\"0x" + Long.toHexString(a.getOffset() - base) + "\""; }

    static String esc(String s) {
        StringBuilder b = new StringBuilder("\"");
        for (char c : s.toCharArray()) {
            if (c == '"' || c == '\\') b.append('\\').append(c);
            else if (c < 0x20) b.append(String.format("\\u%04x", (int) c));
            else b.append(c);
        }
        return b.append('"').toString();
    }

    // Nombre del import al que salta una función (si es un thunk PLT o una función externa).
    String importName(Function f) {
        if (f == null) return null;
        if (f.isExternal()) return f.getName();
        if (f.isThunk()) {
            Function t = f.getThunkedFunction(true);
            if (t != null && t.isExternal()) return t.getName();
        }
        return null;
    }

    @Override
    public void run() throws Exception {
        String outPath = getScriptArgs()[0];
        base = currentProgram.getImageBase().getOffset();
        FunctionManager fm = currentProgram.getFunctionManager();
        Listing listing = currentProgram.getListing();
        SymbolTable st = currentProgram.getSymbolTable();

        java.util.regex.Pattern sig = java.util.regex.Pattern.compile(
            "^[A-Za-z_][A-Za-z0-9_ \\*]*?\\**([A-Za-z_][A-Za-z0-9_]*)\\((.*)\\)$");
        Set<Address> assertNamed = new HashSet<>();
        for (Data d : listing.getDefinedData(true)) {
            if (!d.hasStringValue()) continue;
            Object v = d.getValue();
            if (!(v instanceof String)) continue;
            java.util.regex.Matcher m = sig.matcher((String) v);
            if (!m.matches()) continue;
            Set<Function> fns = new HashSet<>();
            for (Reference r : getReferencesTo(d.getAddress())) {
                Function g = fm.getFunctionContaining(r.getFromAddress());
                if (g != null) fns.add(g);
            }
            if (fns.size() == 1) {
                Function g = fns.iterator().next();
                if (g.getName().equals(m.group(1))) assertNamed.add(g.getEntryPoint());
            }
        }

        try (PrintWriter out = new PrintWriter(new BufferedWriter(new FileWriter(outPath)))) {
            out.println("{\"image_base_ghidra\": \"0x" + Long.toHexString(base) + "\", \"functions\": [");
            boolean first = true;
            int n = 0;
            for (Function f : fm.getFunctions(true)) {
                if (monitor.isCancelled()) break;
                // Nombre exportado original (mangled en C++): símbolo IMPORTED en la entrada.
                String exportName = null;
                for (Symbol s2 : st.getSymbols(f.getEntryPoint()))
                    if (s2.getSource() == SourceType.IMPORTED && !s2.getName().startsWith("FUN_")) { exportName = s2.getName(); break; }
                String src;
                if (f.isThunk()) src = importName(f) != null ? "plt" : "thunk";   // thunk = solo "b otra_funcion"
                else if (exportName != null || f.getSymbol().getSource() == SourceType.IMPORTED) src = "export";
                else if (assertNamed.contains(f.getEntryPoint())) src = "assert";
                else if (f.getName().startsWith("FUN_")) src = "default";
                else src = "other";   // nombres puestos por analizadores de Ghidra (_INIT_0, demangler sin export...)

                StringBuilder sb = new StringBuilder();
                sb.append(first ? "" : ",\n").append("{\"entry\": ").append(hex(f.getEntryPoint()));
                sb.append(", \"name\": ").append(esc(f.getName(true))).append(", \"export_name\": ").append(exportName != null ? esc(exportName) : "null").append(", \"name_source\": \"").append(src).append('"');
                sb.append(", \"ranges\": [");
                boolean fr = true;
                for (AddressRange r : f.getBody().getAddressRanges()) {
                    sb.append(fr ? "" : ", ").append('[').append(hex(r.getMinAddress())).append(", ")
                      .append(hex(r.getMaxAddress().add(1))).append(']');
                    fr = false;
                }
                sb.append(']');
                String thunk = f.isThunk() ? importName(f) : null;
                if (f.isThunk()) {
                    Function t = f.getThunkedFunction(false);
                    sb.append(", \"thunk_target\": ").append(t != null && !t.isExternal() ? hex(t.getEntryPoint()) : "null");
                }
                sb.append(", \"thunk_of\": ").append(thunk != null ? esc(thunk) : "null");

                // Recorre las instrucciones del cuerpo: llamadas y saltos indirectos.
                StringBuilder calls = new StringBuilder(), sw = new StringBuilder(), ij = new StringBuilder();
                InstructionIterator it = listing.getInstructions(f.getBody(), true);
                while (it.hasNext()) {
                    Instruction ins = it.next();
                    FlowType ft = ins.getFlowType();
                    String mnem = ins.getMnemonicString().toLowerCase();
                    if (ft.isCall()) {
                        Address[] flows = ins.getFlows();
                        boolean indirect = ft.isComputed();
                        if (flows.length == 0) {
                            calls.append(calls.length() == 0 ? "" : ", ").append("{\"from\": ").append(hex(ins.getAddress()))
                                 .append(", \"to\": null, \"import\": null, \"indirect\": true}");
                        }
                        for (Address to : flows) {
                            Function callee = fm.getFunctionAt(to);
                            String imp = importName(callee);
                            calls.append(calls.length() == 0 ? "" : ", ").append("{\"from\": ").append(hex(ins.getAddress()))
                                 .append(", \"to\": ").append(to.isExternalAddress() ? "null" : hex(to))
                                 .append(", \"import\": ").append(imp != null ? esc(imp) : "null")
                                 .append(", \"indirect\": ").append(indirect).append('}');
                        }
                    } else if (ft.isJump() && ft.isComputed() && mnem.startsWith("br")) {
                        // "br xN": Ghidra pone los destinos de una switch table como flows/referencias COMPUTED_JUMP.
                        TreeSet<Long> targets = new TreeSet<>();
                        for (Address to : ins.getFlows()) targets.add(to.getOffset() - base);
                        for (Reference r : ins.getReferencesFrom())
                            if (r.getReferenceType().isJump() && !r.getToAddress().isExternalAddress())
                                targets.add(r.getToAddress().getOffset() - base);
                        if (targets.isEmpty() || f.isThunk()) {   // llamada de cola por puntero (o stub PLT)
                            ij.append(ij.length() == 0 ? "" : ", ").append(hex(ins.getAddress()));
                            continue;
                        }
                        sw.append(sw.length() == 0 ? "" : ", ").append("{\"br\": ").append(hex(ins.getAddress())).append(", \"targets\": [");
                        boolean ft2 = true;
                        for (long t : targets) { sw.append(ft2 ? "" : ", ").append("\"0x").append(Long.toHexString(t)).append('"'); ft2 = false; }
                        sw.append("]}");
                    }
                }
                sb.append(", \"switches\": [").append(sw).append("], \"indirect_jumps\": [").append(ij).append("], \"calls\": [").append(calls).append("]}");
                out.print(sb);
                first = false;
                n++;
            }
            out.println("\n]}");
            println("exportadas " + n + " funciones a " + outPath);
        }
    }
}
