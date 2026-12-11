// fc27rt: o runtime do FC 27 Amaral. Carrega os módulos recompilados (.fx) e os executa nativos no ARM64 do Android, com um kernel do
// Horizon em alto nível (memória, threads, sincronização, handles, IPC) e os serviços do sistema implementados aqui. Escrito do zero.
//
// O primeiro objetivo é chegar o mais longe possível no boot e registrar exatamente onde parou: módulo, etapa e o primeiro svc, serviço ou
// comando de serviço que ainda não existe. Com stop_at_missing (padrão), o boot para nesse ponto e devolve o relatório.
#ifndef FC27RT_H
#define FC27RT_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct Fc27RtConfig {
    const char *install_dir;     // current/: fx/<módulo>.fx e ident.tsv (ordem e pilha da thread principal)
    const char *log_path;        // NULL: só stderr/logcat
    const char *saves_dir;       // <saves>/<title ID>
    // RomFS lida no lugar (fsp-srv). Opcionais: sem eles o OpenDataStorage do jogo é registrado como ausente.
    const char *prod_keys, *title_keys, *base, *update;
    int stop_at_missing;         // 1: para no primeiro svc/serviço/comando ausente
    uint32_t timeout_ms;         // 0: sem limite (no app); nos testes, um vigia
    uint64_t reserve_bytes;      // espaço de endereços reservado para o guest (0: 32 GiB)
} Fc27RtConfig;

enum {
    FC27RT_EXITED = 0,           // ExitProcess
    FC27RT_MISSING = 1,          // parou no primeiro ausente (first_missing)
    FC27RT_GUEST_BREAK = 2,      // svcBreak / BRK do próprio jogo (abort, assert)
    FC27RT_GUEST_FAULT = 3,      // falha de memória ou instrução no código do jogo
    FC27RT_TIMEOUT = 4,
    FC27RT_ERROR = -1,           // não deu para começar (arquivo, memória): ver milestone
};

typedef struct Fc27RtResult {
    int status;
    char milestone[256];         // último marco ("main: entrada", "sm:GetServiceHandle(fsp-srv)"…)
    char first_missing[160];     // "svc 0x34 WaitForAddress", "serviço fsp-srv", "fsp-srv cmd 18"…
    char where[160];             // módulo+offset onde o guest estava (falha, break, ausente)
    uint64_t svc_calls, ipc_calls;
    int threads_created;
    char services[512];          // serviços obtidos, na ordem
} Fc27RtResult;

int fc27rt_boot(const Fc27RtConfig *cfg, Fc27RtResult *res);
// Resumo de uma linha por campo para o log e o diagnóstico
int fc27rt_result_text(const Fc27RtResult *r, char *out, int cap);
// Confere o que o runtime precisa do aparelho (slot TLS do bionic livre, contador virtual a 19,2 MHz): texto para o diagnóstico
int fc27rt_host_check(char *out, int cap);

#ifdef __cplusplus
}
#endif
#endif
