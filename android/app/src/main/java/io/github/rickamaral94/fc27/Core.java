package io.github.rickamaral94.fc27;

/** A ponte do app para o libfc27.so (native/app/jni.c). Nenhuma chamada daqui pode rodar na thread da UI. */
final class Core {
    static { System.loadLibrary("fc27"); }
    private Core() {}

    /** stage: 0 identificar, 1 extrair, 2 recompilar */
    interface Progress { void progress(int stage, long done, long total); }

    /** ident.tsv, ou "erro\t<motivo>" */
    static native String identify(String keys, String titleKeys, String base, String update);
    /** "ok\t<caches invalidados>\n" + ident.tsv, ou "erro\t<motivo>". Identifica, extrai o ExeFS e o NRO, recompila e troca a instalação. */
    static native String prepare(String keys, String titleKeys, String base, String update, String root, Progress p);
    static native void cancel(boolean on);
    static native String recover(String root);
    /** ident.tsv da instalação pronta, ou null */
    static native String readyIdent(String root);
    static native String redact(String text, String allowBuildIds);
    static native String builds();
}
