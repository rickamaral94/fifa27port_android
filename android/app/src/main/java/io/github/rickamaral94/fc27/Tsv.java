package io.github.rickamaral94.fc27;

import java.util.LinkedHashMap;
import java.util.Map;

/** Linhas "chave\tvalor" (ident.tsv e as respostas da JNI). */
final class Tsv {
    final Map<String, String> m = new LinkedHashMap<>();

    Tsv(String text) {
        if (text == null) return;
        for (String line : text.split("\n")) {
            int t = line.indexOf('\t');
            if (t > 0) m.put(line.substring(0, t), line.substring(t + 1));
        }
    }

    String s(String k) { String v = m.get(k); return v == null ? "" : v; }
    long l(String k) { try { return Long.parseLong(s(k)); } catch (NumberFormatException e) { return 0; } }
    int i(String k) { return (int) l(k); }

    static final int OK = 0, UNKNOWN_BUILD = 1, BASE_ONLY = 2, MISMATCH = 3, WRONG_GAME = 4, SWITCH2 = 5, ERROR = 6;

    static String verdictText(int v) {
        switch (v) {
            case OK: return "FC 27 de Switch 1, build conhecida";
            case UNKNOWN_BUILD: return "FC 27 de Switch 1, build fora da lista (identificada e registrada)";
            case BASE_ONLY: return "FC 27 de Switch 1, só o jogo-base";
            case MISMATCH: return "base e update não combinam";
            case WRONG_GAME: return "não é o FC 27";
            case SWITCH2: return "edição de Switch 2 (outro alvo)";
            default: return "não foi possível ler";
        }
    }
}
