package io.github.rickamaral94.fc27;

/** A ponte para o libfc27core.so (native/fc27core/src/jni.c). Nenhuma chamada daqui pode rodar na thread da UI. */
final class Core {
    static { System.loadLibrary("fc27core"); }
    private Core() {}

    interface Progress { void progress(String step, long done, long total); }

    /** Identifica base (+ update) e devolve o ident.tsv; grava em save quando dado. */
    static native String identify(String keys, String base, String update, String work, String save);
    /** "ok\tlivre\tpreciso" ou "falta\tlivre\tpreciso\tmensagem" */
    static native String spaceCheck(String dir, long content);
    static native String recover(String root);
    /** "" ou o erro */
    static native String begin(String root);
    static native void abort(String root);
    /** "ok\t<caches invalidados>" ou "erro\tmensagem" */
    static native String commit(String root, String identPath);
    /** ident.tsv da instalação pronta, ou null */
    static native String readyIdent(String root);
    /** "" ou o erro do nximport */
    static native String importNup(String out, String[] inputs, String baseTid, Progress p);
    static native void cancel(boolean on);
    static native String redact(String text, String allowBuildIds);
    /** "rc\t<0|1|-1>\n" + relatório */
    static native String selftest(byte[] nso, int variant);
    static native String profiles();
    static native String vulkanInfo();
}
