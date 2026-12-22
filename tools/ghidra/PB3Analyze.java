// Ghidra headless post-script: names functions from assert __PRETTY_FUNCTION__ strings,
// lists callers of key imports and decompiles entry points. Output: args[0] (txt file).
import ghidra.app.script.GhidraScript;
import ghidra.app.decompiler.*;
import ghidra.program.model.listing.*;
import ghidra.program.model.data.StringDataInstance;
import ghidra.program.model.symbol.*;
import ghidra.program.model.address.*;
import java.io.*;
import java.util.*;
import java.util.regex.*;

public class PB3Analyze extends GhidraScript {
    PrintWriter out;
    DecompInterface dec;

    @Override
    public void run() throws Exception {
        String outPath = getScriptArgs().length > 0 ? getScriptArgs()[0] : "/tmp/pb3_ghidra.txt";
        out = new PrintWriter(new FileWriter(outPath));
        FunctionManager fm = currentProgram.getFunctionManager();
        Listing listing = currentProgram.getListing();
        out.println("# functions total: " + fm.getFunctionCount());

        // 1) rename FUN_* from assert pretty-function strings
        Pattern sig = Pattern.compile("^[A-Za-z_][A-Za-z0-9_ \\*]*?\\**([A-Za-z_][A-Za-z0-9_]*)\\((.*)\\)$");
        int renamed = 0;
        Map<String, String> sigOf = new HashMap<>();
        for (Data d : listing.getDefinedData(true)) {
            if (!d.hasStringValue()) continue;
            String s = StringDataInstance.getStringDataInstance(d).getStringValue();
            if (s == null || s.contains("ExitGames") || s.contains("std::")) continue;
            Matcher m = sig.matcher(s);
            if (!m.matches()) continue;
            String name = m.group(1);
            Set<Function> fns = new HashSet<>();
            for (Reference r : getReferencesTo(d.getAddress())) {
                Function f = fm.getFunctionContaining(r.getFromAddress());
                if (f != null) fns.add(f);
            }
            if (fns.size() == 1) {
                Function f = fns.iterator().next();
                if (f.getName().startsWith("FUN_")) {
                    try { f.setName(name, SourceType.ANALYSIS); renamed++; sigOf.put(name, s); } catch (Exception e) { }
                }
            }
        }
        out.println("# renamed from assert strings: " + renamed);

        dec = new DecompInterface();
        dec.openProgram(currentProgram);

        // 2) callers of interesting imports
        String[] imports = {"ALooper_pollOnce", "ANativeWindow_fromSurface", "AAssetManager_open", "AAsset_read",
            "fopen", "slCreateEngine", "vkQueuePresentKHR", "vkQueueSubmit", "vkCreateInstance", "vkCreateAndroidSurfaceKHR",
            "ASensorEventQueue_getEvents", "socket", "connect", "getaddrinfo", "dlopen", "dlsym", "__system_property_get",
            "pthread_create", "inflate", "LzmaDec_DecodeReal_3", "opus_decode"};
        Map<String, Set<Function>> callers = new LinkedHashMap<>();
        for (Function f : fm.getFunctions(true)) {
            String n = f.isThunk() && f.getThunkedFunction(true) != null ? f.getThunkedFunction(true).getName() : f.getName();
            for (String imp : imports) if (n.equals(imp)) {
                callers.computeIfAbsent(imp, k -> new TreeSet<>(Comparator.comparing(Function::getName)))
                       .addAll(f.getCallingFunctions(monitor));
            }
        }
        for (Function f : fm.getExternalFunctions()) for (String imp : imports) if (f.getName().equals(imp))
            callers.computeIfAbsent(imp, k -> new TreeSet<>(Comparator.comparing(Function::getName))).addAll(f.getCallingFunctions(monitor));
        out.println("\n## Callers of key imports");
        for (var e : callers.entrySet()) {
            StringBuilder sb = new StringBuilder();
            for (Function c : e.getValue()) sb.append(c.getName()).append("@").append(c.getEntryPoint()).append(" ");
            out.println(e.getKey() + " <- " + sb);
        }

        // 3) callers of the APP_CMD switch / loop: functions referencing ALooper_pollOnce get callees listed
        out.println("\n## Callees of loop-ish functions");
        Set<Function> loopFns = new LinkedHashSet<>();
        if (callers.containsKey("ALooper_pollOnce")) loopFns.addAll(callers.get("ALooper_pollOnce"));
        if (callers.containsKey("vkQueuePresentKHR")) loopFns.addAll(callers.get("vkQueuePresentKHR"));
        for (String n : new String[]{"AGAPI_DrawFrame", "AGAPI_BeginFrame", "JNI_OnLoad", "android_main"})
            for (Function f : getGlobalFunctions(n)) loopFns.add(f);
        for (Function f : loopFns) {
            StringBuilder sb = new StringBuilder();
            for (Function c : f.getCalledFunctions(monitor)) sb.append(c.getName()).append(" ");
            out.println(f.getName() + "@" + f.getEntryPoint() + " (size " + f.getBody().getNumAddresses() + ") -> " + sb);
            for (Function p : f.getCallingFunctions(monitor)) out.println("   called by " + p.getName() + "@" + p.getEntryPoint());
        }

        // 4) decompile selected functions
        out.println("\n## Decompilation");
        Set<Function> toDec = new LinkedHashSet<>(loopFns);
        for (Function f : fm.getFunctions(true)) {
            String n = f.getName();
            if (n.startsWith("Java_net_apex") || n.equals("JNI_OnLoad")) toDec.add(f);
        }
        for (String imp : new String[]{"AAssetManager_open", "slCreateEngine", "getaddrinfo", "dlopen"})
            if (callers.containsKey(imp)) toDec.addAll(callers.get(imp));
        for (Function f : toDec) {
            DecompileResults r = dec.decompileFunction(f, 120, monitor);
            out.println("\n/* ===== " + f.getName() + " @ " + f.getEntryPoint() + " ===== */");
            if (r != null && r.decompileCompleted()) {
                String c = r.getDecompiledFunction().getC();
                String[] lines = c.split("\n");
                for (int i = 0; i < Math.min(lines.length, 250); i++) out.println(lines[i]);
                if (lines.length > 250) out.println("/* ... truncated, " + lines.length + " lines */");
            } else out.println("/* decompile failed */");
        }

        // 5) all named functions list
        out.println("\n## Named (non FUN_) functions");
        for (Function f : fm.getFunctions(true))
            if (!f.getName().startsWith("FUN_") && !f.isThunk()) out.println(f.getEntryPoint() + " " + f.getName() + " " + f.getBody().getNumAddresses());
        out.close();
    }
}
