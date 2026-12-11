package io.github.rickamaral94.fc27;

/** O runtime do jogo (native/rt), usado só no processo :game (GameActivity): ele inicia uma vez por processo. */
final class Game {
    static { System.loadLibrary("fc27"); }
    private Game() {}

    static final int EXITED = 0, MISSING = 1, GUEST_BREAK = 2, GUEST_FAULT = 3, TIMEOUT = 4, ERROR = -1;

    static native String hostCheck();
    /** Bloqueia até o fim do boot: "status\t<n>\n" + resumo (resultado, marco, primeiro ausente, onde, contadores, serviços). */
    static native String boot(String installDir, String logPath, String savesDir, String keys, String titleKeys, String base, String update, boolean stopAtMissing);
    /** Prepara o programa de teste do runtime como uma instalação mínima em dir. "" ou o erro. */
    static native String selftestInstall(byte[] nso, String dir);
}
