// JNI do fc27core para io.github.rickamaral94.fc27.Core (o app próprio). Toda chamada pesada roda na thread de trabalho do app, nunca na UI.
#include <jni.h>
#include <android/log.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "fc27.h"
#include "nximport.h"
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#define TAG "fc27"
#define FN(name) JNIEXPORT JNICALL Java_io_github_rickamaral94_fc27_Core_##name

static char *dup_str(JNIEnv *env, jstring s) {
    if (!s) return NULL;
    const char *c = (*env)->GetStringUTFChars(env, s, NULL);
    char *r = strdup(c ? c : "");
    if (c) (*env)->ReleaseStringUTFChars(env, s, c);
    return r;
}
static jstring jstr(JNIEnv *env, const char *s) { return (*env)->NewStringUTF(env, s ? s : ""); }

// identify(keys, base, update, work, savePath) → ident.tsv (também gravado em savePath quando dado)
jstring FN(identify)(JNIEnv *env, jclass c, jstring keys, jstring base, jstring upd, jstring work, jstring save) {
    char *k = dup_str(env, keys), *b = dup_str(env, base), *u = dup_str(env, upd), *w = dup_str(env, work), *sv = dup_str(env, save);
    Fc27Ident id; char tsv[4096] = "";
    fc27_identify(k, b, u && *u ? u : NULL, w, &id);
    fc27_ident_tsv(&id, tsv, sizeof tsv);
    if (sv && *sv) { FILE *f = fopen(sv, "w"); if (f) { fputs(tsv, f); fclose(f); } }
    __android_log_print(ANDROID_LOG_INFO, TAG, "identificação: veredito %d, %s main %s", id.verdict, id.display, id.main_build);
    free(k); free(b); free(u); free(w); free(sv);
    return jstr(env, tsv);
}

// spaceCheck(dir, content) → "ok\t<livre>\t<preciso>" ou "falta\t<livre>\t<preciso>\t<mensagem>"
jstring FN(spaceCheck)(JNIEnv *env, jclass c, jstring dir, jlong content) {
    char *d = dup_str(env, dir); Fc27Space sp; char out[700];
    int rc = fc27_space_check(d, (uint64_t)content, &sp);
    if (!rc) snprintf(out, sizeof out, "ok\t%llu\t%llu", (unsigned long long)sp.free_bytes, (unsigned long long)sp.need_bytes);
    else snprintf(out, sizeof out, "falta\t%llu\t%llu\t%s", (unsigned long long)sp.free_bytes, (unsigned long long)sp.need_bytes, fc27_last_error());
    free(d);
    return jstr(env, out);
}

jstring FN(recover)(JNIEnv *env, jclass c, jstring root) {
    char *r = dup_str(env, root); char what[200] = "", out[800];
    mkdir(r, 0755);
    if (fc27_install_recover(r, what, sizeof what)) snprintf(out, sizeof out, "erro: %s", fc27_last_error());
    else snprintf(out, sizeof out, "%s", what);
    free(r);
    return jstr(env, out);
}

jstring FN(begin)(JNIEnv *env, jclass c, jstring root) {
    char *r = dup_str(env, root); int rc = fc27_install_begin(r); free(r);
    return jstr(env, rc ? fc27_last_error() : "");
}
void FN(abort)(JNIEnv *env, jclass c, jstring root) { char *r = dup_str(env, root); fc27_install_abort(r); free(r); }

// commit(root, identPath): lê o ident.tsv que identify gravou e promove o staging
jstring FN(commit)(JNIEnv *env, jclass c, jstring root, jstring identPath) {
    char *r = dup_str(env, root), *ip = dup_str(env, identPath); Fc27Ident id; int inv = 0; char out[700];
    if (fc27_ident_read_tsv(ip, &id) || fc27_install_commit(r, &id, &inv)) snprintf(out, sizeof out, "erro\t%s", fc27_last_error());
    else snprintf(out, sizeof out, "ok\t%d", inv);
    free(r); free(ip);
    return jstr(env, out);
}

jstring FN(readyIdent)(JNIEnv *env, jclass c, jstring root) {
    char *r = dup_str(env, root); Fc27Ident id; char tsv[4096];
    int ok = fc27_install_ready(r, &id);
    free(r);
    if (!ok) return NULL;
    fc27_ident_tsv(&id, tsv, sizeof tsv);
    return jstr(env, tsv);
}

typedef struct Prog { JNIEnv *env; jobject cb; jmethodID m; } Prog;
static void prog_cb(void *u, const char *step, long long done, long long total) {
    Prog *p = u;
    jstring s = (*p->env)->NewStringUTF(p->env, step ? step : "");
    (*p->env)->CallVoidMethod(p->env, p->cb, p->m, s, (jlong)done, (jlong)total);
    (*p->env)->DeleteLocalRef(p->env, s);
    if ((*p->env)->ExceptionCheck(p->env)) { (*p->env)->ExceptionClear(p->env); nximport_cancel(1); }
}

// importNup(out, inputs[], baseTid, progresso) → "" ou o erro
jstring FN(importNup)(JNIEnv *env, jclass c, jstring out, jobjectArray inputs, jstring baseTid, jobject cb) {
    char *o = dup_str(env, out), *t = dup_str(env, baseTid);
    int n = (*env)->GetArrayLength(env, inputs);
    char **in = calloc((size_t)n, sizeof *in);
    for (int i = 0; i < n; i++) in[i] = dup_str(env, (jstring)(*env)->GetObjectArrayElement(env, inputs, i));
    Prog p = { env, cb, cb ? (*env)->GetMethodID(env, (*env)->GetObjectClass(env, cb), "progress", "(Ljava/lang/String;JJ)V") : NULL };
    nximport_cancel(0);
    int rc = nximport_write_nup(o, (const char **)in, n, t, cb ? prog_cb : NULL, &p);
    char err[600]; snprintf(err, sizeof err, "%s", rc ? nximport_last_error() : "");
    for (int i = 0; i < n; i++) free(in[i]);
    free(in); free(o); free(t);
    return jstr(env, err);
}
void FN(cancel)(JNIEnv *env, jclass c, jboolean on) { nximport_cancel(on ? 1 : 0); }

jstring FN(redact)(JNIEnv *env, jclass c, jstring text, jstring allow) {
    const char *s = (*env)->GetStringUTFChars(env, text, NULL); size_t n = strlen(s);
    char *a = dup_str(env, allow);
    size_t cap = n * 2 + 4096; char *out = malloc(cap);
    long r = out ? fc27_redact(s, n, a, out, cap) : -1;
    (*env)->ReleaseStringUTFChars(env, text, s);
    jstring res = jstr(env, r < 0 ? "[o diagnóstico não pôde ser limpo; nada foi incluído]" : out);
    free(out); free(a);
    return res;
}

jstring FN(selftest)(JNIEnv *env, jclass c, jbyteArray nso, jint variant) {
    jsize n = (*env)->GetArrayLength(env, nso);
    uint8_t *b = malloc((size_t)n); (*env)->GetByteArrayRegion(env, nso, 0, n, (jbyte *)b);
    char *rep = malloc(16384); rep[0] = 0;
    int rc = fc27_selftest_run(b, (size_t)n, variant, rep, 16384);
    char *out = malloc(16500); snprintf(out, 16500, "rc\t%d\n%s", rc, rep);
    jstring s = jstr(env, out);
    free(b); free(rep); free(out);
    return s;
}

jstring FN(profiles)(JNIEnv *env, jclass c) {
    const Fc27Build *b; int n = fc27_builds(&b); char out[4096]; size_t at = 0;
    at += (size_t)snprintf(out + at, sizeof out - at, "origem\t%s\n", fc27_profile_source());
    for (int i = 0; i < n && at < sizeof out; i++)
        at += (size_t)snprintf(out + at, sizeof out - at, "%s\tv%u\tmain %s\tsdk %s\t60fps %s\t%s\n", b[i].display, b[i].version, b[i].main_build, b[i].sdk_build,
                               b[i].fps_lock ? "sim" : "não", b[i].status);
    return jstr(env, out);
}

// O driver Vulkan do sistema (o que o carregador do Android entrega; o runtime pode usar outro, como o Turnip, e o log dele diz qual)
jstring FN(vulkanInfo)(JNIEnv *env, jclass c) {
    char out[1024] = "vulkan: indisponível";
    void *lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return jstr(env, out);
    PFN_vkGetInstanceProcAddr gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr");
    PFN_vkCreateInstance ci = gipa ? (PFN_vkCreateInstance)gipa(NULL, "vkCreateInstance") : NULL;
    VkApplicationInfo ai = { VK_STRUCTURE_TYPE_APPLICATION_INFO, NULL, "fc27-diag", 1, NULL, 0, VK_API_VERSION_1_2 };
    VkInstanceCreateInfo ii = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, NULL, 0, &ai, 0, NULL, 0, NULL };
    VkInstance inst = VK_NULL_HANDLE;
    if (ci && ci(&ii, NULL, &inst) == VK_SUCCESS) {
        PFN_vkEnumeratePhysicalDevices ep = (PFN_vkEnumeratePhysicalDevices)gipa(inst, "vkEnumeratePhysicalDevices");
        PFN_vkGetPhysicalDeviceProperties2 gp = (PFN_vkGetPhysicalDeviceProperties2)gipa(inst, "vkGetPhysicalDeviceProperties2");
        PFN_vkDestroyInstance di = (PFN_vkDestroyInstance)gipa(inst, "vkDestroyInstance");
        uint32_t n = 1; VkPhysicalDevice pd;
        if (ep && gp && ep(inst, &n, &pd) >= 0 && n) {
            VkPhysicalDeviceDriverProperties dp = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES };
            VkPhysicalDeviceProperties2 p2 = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &dp };
            gp(pd, &p2);
            uint32_t v = p2.properties.apiVersion;
            snprintf(out, sizeof out, "gpu\t%s\nvulkan_api\t%u.%u.%u\ndriver_name\t%s\ndriver_info\t%s\ndriver_version_raw\t0x%08x\n",
                     p2.properties.deviceName, VK_API_VERSION_MAJOR(v), VK_API_VERSION_MINOR(v), VK_API_VERSION_PATCH(v), dp.driverName, dp.driverInfo,
                     p2.properties.driverVersion);
        }
        if (di) di(inst, NULL);
    }
    dlclose(lib);
    return jstr(env, out);
}
