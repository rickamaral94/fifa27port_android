package io.github.rickamaral94.fc27;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;
import android.view.InputDevice;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;

/**
 * Os controles do aparelho. O Android pode mostrar o mesmo controle físico como vários InputDevices (no Odin, o controle integrado aparece
 * com um id para os botões e outro para os analógicos); aqui eles são agrupados pelo descritor, então cada controle físico aparece uma vez.
 * O preferido fica salvo (SharedPreferences) e sobrevive a fechar o app; o serviço hid do runtime vai lê-lo.
 */
final class Controls {
    private Controls() {}

    static final class Pad {
        final String descriptor, name;
        final boolean builtIn;
        final List<Integer> ids = new ArrayList<>();
        Pad(String d, String n, boolean b) { descriptor = d; name = n; builtIn = b; }
        @Override public String toString() { return name + (builtIn ? " (integrado)" : " (externo)") + (ids.size() > 1 ? " [" + ids.size() + " entradas do Android]" : ""); }
    }

    static boolean isPad(InputDevice d) {
        if (d == null || d.isVirtual()) return false;
        int s = d.getSources();
        return (s & InputDevice.SOURCE_GAMEPAD) == InputDevice.SOURCE_GAMEPAD || (s & InputDevice.SOURCE_JOYSTICK) == InputDevice.SOURCE_JOYSTICK;
    }

    static List<Pad> list() {
        Map<String, Pad> by = new LinkedHashMap<>();
        for (int id : InputDevice.getDeviceIds()) {
            InputDevice d = InputDevice.getDevice(id);
            if (!isPad(d)) continue;
            boolean builtIn = Build.VERSION.SDK_INT >= 29 && !d.isExternal();
            Pad p = by.get(d.getDescriptor());
            if (p == null) by.put(d.getDescriptor(), p = new Pad(d.getDescriptor(), d.getName(), builtIn));
            p.ids.add(id);
        }
        List<Pad> out = new ArrayList<>(by.values());
        out.sort((a, b) -> Boolean.compare(b.builtIn, a.builtIn));   // o integrado primeiro
        return out;
    }

    private static SharedPreferences prefs(Context c) { return c.getSharedPreferences("fc27", Context.MODE_PRIVATE); }
    static void setPreferred(Context c, Pad p) { prefs(c).edit().putString("pad_descriptor", p.descriptor).putString("pad_name", p.name).apply(); }
    static String preferredName(Context c) { return prefs(c).getString("pad_name", ""); }

    /** O preferido, se conectado; senão o primeiro (integrado antes de externo). */
    static Pad current(Context c) {
        List<Pad> l = list();
        String want = prefs(c).getString("pad_descriptor", null);
        for (Pad p : l) if (p.descriptor.equals(want)) return p;
        return l.isEmpty() ? null : l.get(0);
    }

    static String describe(Context c) {
        List<Pad> l = list();
        if (l.isEmpty()) return "Nenhum controle detectado.";
        StringBuilder b = new StringBuilder();
        Pad cur = current(c);
        for (Pad p : l) b.append(p == cur ? "▶ " : "   ").append(p).append('\n');
        String pref = preferredName(c);
        if (!pref.isEmpty() && (cur == null || !cur.name.equals(pref))) b.append("(o preferido, ").append(pref).append(", não está conectado)\n");
        return b.toString();
    }
}
