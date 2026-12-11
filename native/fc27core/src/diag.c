// Limpeza do texto do diagnóstico exportado: fica o que identifica a build e o problema, sai o que é do jogador.
//  - sequências hex de 32+ dígitos (chaves, title keys, rights IDs, hashes de arquivos do jogador), salvo os build IDs permitidos;
//  - o valor de linhas do tipo "<nome de chave> = …" (prod.keys colado num log);
//  - caminhos do armazenamento do usuário (/storage, /sdcard, content://): fica só a extensão; a pasta do próprio app vira "<app>";
//  - endereços de e-mail.
#include "fc27.h"
#include "fc27_err.h"

#include <ctype.h>
#include <stdlib.h>

typedef struct Out { char *p; size_t n, cap; int over; } Out;
static void put(Out *o, const char *s, size_t n) {
    if (o->n + n >= o->cap) { o->over = 1; return; }
    memcpy(o->p + o->n, s, n); o->n += n;
}
static void puts_(Out *o, const char *s) { put(o, s, strlen(s)); }

static int allowed(const char *h, size_t n, const char *allow) {
    if (n != 32) return 0;
    char low[33]; for (size_t i = 0; i < 32; i++) low[i] = (char)tolower((unsigned char)h[i]); low[32] = 0;
    if (fc27_build_by_main(low)) return 1;
    const Fc27Build *b; int nb = fc27_builds(&b);
    for (int i = 0; i < nb; i++) if (!strcmp(b[i].sdk_build, low)) return 1;
    if (allow) { const char *f = strstr(allow, low); if (f && (f == allow || f[-1] == ' ') && (f[32] == 0 || f[32] == ' ')) return 1; }
    return 0;
}

static int key_line(const char *s, size_t n) {   // "algo_key_algo = ..." ou "...kek... :"
    size_t eq = 0; while (eq < n && s[eq] != '=' && s[eq] != ':') eq++;
    if (eq == n || eq > 80) return 0;
    char low[96]; size_t k = 0;
    for (size_t i = 0; i < eq && k < sizeof low - 1; i++) low[k++] = (char)tolower((unsigned char)s[i]);
    low[k] = 0;
    return strstr(low, "key") || strstr(low, "kek") || strstr(low, "_source") || strstr(low, "secret") || strstr(low, "password") || strstr(low, "senha");
}

static int path_start(const char *s, size_t left) {
    static const char *const pre[] = { "/storage/", "/sdcard/", "/mnt/media_rw/", "/mnt/user/", "content://", "/data/media/", NULL };
    for (int i = 0; pre[i]; i++) { size_t l = strlen(pre[i]); if (left >= l && !memcmp(s, pre[i], l)) return 1; }
    return 0;
}

long fc27_redact(const char *in, size_t n, const char *allow, char *out, size_t cap) {
    Out o = { out, 0, cap, 0 };
    size_t i = 0;
    while (i < n) {
        size_t ls = i, le = i; while (le < n && in[le] != '\n') le++;
        const char *line = in + ls; size_t ll = le - ls;
        // linha de chave: mantém o nome, tira o valor
        size_t lead = 0; while (lead < ll && (line[lead] == ' ' || line[lead] == '\t')) lead++;
        if (key_line(line + lead, ll - lead)) {
            size_t eq = lead; while (eq < ll && line[eq] != '=' && line[eq] != ':') eq++;
            put(&o, line, eq + 1); puts_(&o, " [removido]");
        } else {
            size_t j = 0;
            while (j < ll) {
                const char *s = line + j; size_t left = ll - j;
                if (isxdigit((unsigned char)*s) && (j == 0 || !isalnum((unsigned char)s[-1]))) {
                    size_t h = 0; while (h < left && isxdigit((unsigned char)s[h])) h++;
                    if (h >= 32 && (h == left || !isalnum((unsigned char)s[h]))) {
                        if (allowed(s, h, allow)) put(&o, s, h); else puts_(&o, "[hex removido]");
                        j += h; continue;
                    }
                }
                if (path_start(s, left)) {
                    size_t e = 0; while (e < left && s[e] != ' ' && s[e] != '\t' && s[e] != '"' && s[e] != '\'' && s[e] != ')' && s[e] != ',') e++;
                    const char *app = NULL;
                    for (size_t k = 0; k + 14 <= e; k++) if (!memcmp(s + k, "/Android/data/", 14)) { app = s + k + 14; break; }
                    if (app) {   // a pasta do próprio app: <app>/resto
                        const char *slash = memchr(app, '/', (size_t)(s + e - app));
                        puts_(&o, "<app>"); if (slash) put(&o, slash, (size_t)(s + e - slash));
                    } else {
                        const char *dot = NULL; for (size_t k = e; k > 0; k--) { if (s[k - 1] == '/') break; if (s[k - 1] == '.') { dot = s + k - 1; break; } }
                        puts_(&o, "<arquivo do usuário>");
                        if (dot && (size_t)(s + e - dot) <= 8) put(&o, dot, (size_t)(s + e - dot));
                    }
                    j += e; continue;
                }
                if (*s == '@' && j > 0 && isalnum((unsigned char)s[-1])) {   // e-mail: volta até o começo do usuário
                    size_t back = o.n; while (back > 0 && (isalnum((unsigned char)o.p[back - 1]) || strchr("._%+-", o.p[back - 1]))) back--;
                    size_t e = 1; while (e < left && (isalnum((unsigned char)s[e]) || s[e] == '.' || s[e] == '-')) e++;
                    if (memchr(s, '.', e)) { o.n = back; puts_(&o, "[e-mail]"); j += e; continue; }
                }
                put(&o, s, 1); j++;
            }
        }
        if (le < n) put(&o, "\n", 1);
        i = le + 1;
    }
    if (o.over) return fc27_fail("diagnóstico: o texto limpo não coube em %zu bytes", cap);
    out[o.n] = 0;
    return (long)o.n;
}
