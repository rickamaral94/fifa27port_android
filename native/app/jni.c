// JNI do app FC 27 Amaral (libfc27.so):
//   io.github.rickamaral94.fc27.Core — o lado do app: identificar, preparar (com progresso e cancelamento), instalação, diagnóstico
//   io.github.rickamaral94.fc27.Game — o lado do jogo, no processo :game: o runtime (fc27rt_boot) e o autoteste
// Nenhuma chamada daqui roda na thread da UI.
#include <jni.h>
#include <android/log.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "fc27.h"
#include "fc27rt.h"

#define TAG "fc27"
#define CORE(name) JNIEXPORT JNICALL Java_io_github_rickamaral94_fc27_Core_##name
#define GAME(name) JNIEXPORT JNICALL Java_io_github_rickamaral94_fc27_Game_##name

static char *dup_str(JNIEnv *env, jstring s) {
    if (!s) return NULL;
    const char *c = (*env)->GetStringUTFChars(env, s, NULL);
    char *r = strdup(c ? c : "");
    if (c) (*env)->ReleaseStringUTFChars(env, s, c);
    if (r && !*r) { free(r); r = NULL; }
    return r;
}
static jstring jstr(JNIEnv *env, const char *s) { return (*env)->NewStringUTF(env, s ? s : ""); }

static volatile int g_cancel;

// identify(keys, titleKeys, base, update) → ident.tsv (a mensagem vai no campo message), ou "erro\t<motivo>"
jstring CORE(identify)(JNIEnv *env, jclass c, jstring keys, jstring tkeys, jstring base, jstring upd) {
    char *k = dup_str(env, keys), *t = dup_str(env, tkeys), *b = dup_str(env, base), *u = dup_str(env, upd);
    Fc27Inputs in = { k, t, b, u };
    Fc27Ident id;
    char *out = malloc(8192);
    if (fc27_identify(&in, &id)) snprintf(out, 8192, "erro\t%s\n", fc27_last_error());
    else fc27_ident_tsv(&id, out, 8192);
    __android_log_print(ANDROID_LOG_INFO, TAG, "identificação: veredito %d, %s, main %s", id.verdict, id.display, id.main_build);
    jstring r = jstr(env, out);
    free(out); free(k); free(t); free(b); free(u);
    return r;
}

typedef struct { JNIEnv *env; jobject cb; jmethodID m; } Prog;
static int prog_cb(void *ctx, int stage, uint64_t done, uint64_t total) {
    Prog *p = ctx;
    if (p->cb) (*p->env)->CallVoidMethod(p->env, p->cb, p->m, (jint)stage, (jlong)done, (jlong)total);
    return g_cancel;
}

// prepare(keys, titleKeys, base, update, root, progress) → "ok\t<caches invalidados>\n" + ident.tsv, ou "erro\t<motivo>"
jstring CORE(prepare)(JNIEnv *env, jclass c, jstring keys, jstring tkeys, jstring base, jstring upd, jstring root, jobject cb) {
    char *k = dup_str(env, keys), *t = dup_str(env, tkeys), *b = dup_str(env, base), *u = dup_str(env, upd), *r = dup_str(env, root);
    g_cancel = 0;
    Prog p = { env, cb, NULL };
    if (cb) p.m = (*env)->GetMethodID(env, (*env)->GetObjectClass(env, cb), "progress", "(IJJ)V");
    Fc27Inputs in = { k, t, b, u };
    Fc27Ident id; int inval = 0;
    char *out = malloc(9000);
    if (r) mkdir(r, 0755);
    if (!r || fc27_prepare(&in, r, prog_cb, &p, &id, &inval)) snprintf(out, 9000, "erro\t%s", r ? fc27_last_error() : "pasta da instalação ausente");
    else { int n = snprintf(out, 9000, "ok\t%d\n", inval); fc27_ident_tsv(&id, out + n, (size_t)(9000 - n)); }
    jstring js = jstr(env, out);
    free(out); free(k); free(t); free(b); free(u); free(r);
    return js;
}

void CORE(cancel)(JNIEnv *env, jclass c, jboolean on) { g_cancel = on ? 1 : 0; }

jstring CORE(recover)(JNIEnv *env, jclass c, jstring root) {
    char *r = dup_str(env, root); char what[200] = "", out[800];
    if (!r) return jstr(env, "");
    mkdir(r, 0755);
    if (fc27_install_recover(r, what, sizeof what)) snprintf(out, sizeof out, "erro: %s", fc27_last_error());
    else snprintf(out, sizeof out, "%s", what);
    free(r);
    return jstr(env, out);
}

// ident.tsv da instalação pronta, ou null
jstring CORE(readyIdent)(JNIEnv *env, jclass c, jstring root) {
    char *r = dup_str(env, root);
    Fc27Ident id;
    jstring out = NULL;
    if (r && fc27_install_ready(r, &id)) { char tsv[4096]; fc27_ident_tsv(&id, tsv, sizeof tsv); out = jstr(env, tsv); }
    free(r);
    return out;
}

jstring CORE(redact)(JNIEnv *env, jclass c, jstring text, jstring allow) {
    const char *t = (*env)->GetStringUTFChars(env, text, NULL);
    char *a = dup_str(env, allow);
    size_t n = strlen(t), cap = n + 1024;
    char *out = malloc(cap);
    long m = fc27_redact(t, n, a ? a : "", out, cap);
    if (m < 0) m = 0;
    out[m] = 0;
    (*env)->ReleaseStringUTFChars(env, text, t);
    jstring r = jstr(env, out);
    free(out); free(a);
    return r;
}

jstring CORE(builds)(JNIEnv *env, jclass c) {
    const Fc27Build *b; int n = fc27_builds(&b);
    char out[2048]; size_t at = 0;
    for (int i = 0; i < n && at < sizeof out; i++)
        at += (size_t)snprintf(out + at, sizeof out - at, "%u\t%s\tmain %s\n", b[i].version, b[i].display, b[i].main_build);
    return jstr(env, out);
}

// ---- processo :game ---------------------------------------------------------------------------------------------------------------
jstring GAME(hostCheck)(JNIEnv *env, jclass c) { char out[512]; fc27rt_host_check(out, sizeof out); return jstr(env, out); }

// boot(install, log, saves, keys, titleKeys, base, update, stopAtMissing) → "status\t<n>\n" + o resumo. Bloqueia até o fim.
jstring GAME(boot)(JNIEnv *env, jclass c, jstring install, jstring log, jstring saves, jstring keys, jstring tkeys, jstring base, jstring upd, jboolean stop) {
    char *i = dup_str(env, install), *l = dup_str(env, log), *s = dup_str(env, saves), *k = dup_str(env, keys), *t = dup_str(env, tkeys),
         *b = dup_str(env, base), *u = dup_str(env, upd);
    Fc27RtConfig cfg = { i, l, s, k, t, b, u, stop ? 1 : 0, 0, 0 };
    Fc27RtResult *res = calloc(1, sizeof *res);
    int st = fc27rt_boot(&cfg, res);
    char *out = malloc(4096);
    int n = snprintf(out, 4096, "status\t%d\n", st);
    fc27rt_result_text(res, out + n, 4096 - n);
    jstring r = jstr(env, out);
    free(out); free(res); free(i); free(l); free(s); free(k); free(t); free(b); free(u);
    return r;
}

// selftestInstall(nso, dir) → "" ou o erro: prepara o programa de teste do runtime como uma instalação mínima
jstring GAME(selftestInstall)(JNIEnv *env, jclass c, jbyteArray nso, jstring dir) {
    char *d = dup_str(env, dir);
    jsize n = (*env)->GetArrayLength(env, nso);
    jbyte *p = (*env)->GetByteArrayElements(env, nso, NULL);
    char rep[4096];
    fc27_rm_tree(d);
    int rc = fc27_install_test_module((const uint8_t *)p, (size_t)n, d, rep, sizeof rep);
    (*env)->ReleaseByteArrayElements(env, nso, p, JNI_ABORT);
    free(d);
    return jstr(env, rc ? fc27_last_error() : "");
}
