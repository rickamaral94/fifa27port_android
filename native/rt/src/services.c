// Serviços do sistema implementados pelo runtime. Por enquanto: o gerenciador de serviços (porta "sm:"), em CMIF e em TIPC.
// Cada serviço que o jogo pede e que ainda não existe aqui é registrado como o primeiro ausente; com stop_at_missing desligado, o jogo
// recebe um objeto vazio cujos comandos são todos registrados como ausentes, para dar para ver até onde o boot vai.
#include "rt.h"

#include <stdio.h>
#include <string.h>

#define SM_RESULT(d) (21u | (uint32_t)(d) << 9)

typedef struct Reg { const char *name; const SvcDef *def; } Reg;

// --- sm: ------------------------------------------------------------------------------------------------------------------------
static void note_service(const char *name) {
    if (!g_rt.res) return;
    size_t n = strlen(g_rt.res->services);
    if (n + strlen(name) + 2 < sizeof g_rt.res->services) snprintf(g_rt.res->services + n, sizeof g_rt.res->services - n, "%s%s", n ? " " : "", name);
}

static uint32_t sm_register_client(SvcObj *self, IpcReq *rq, IpcResp *rs) { (void)self; (void)rq; (void)rs; return RC_OK; }

static const SvcDef k_empty = { "vazio", NULL, 0 };

static uint32_t sm_get_service(SvcObj *self, IpcReq *rq, IpcResp *rs) {
    (void)self;
    char name[9] = {0};
    uint64_t v = in_u64(rq, 0);
    memcpy(name, &v, 8);
    if (!name[0]) return SM_RESULT(6);           // InvalidServiceName
    rt_milestone("sm:GetServiceHandle(%s)", name);
    SvcObj *o = service_lookup(name);
    if (!o) {
        rt_missing("serviço %s", name);          // com stop_at_missing não volta
        o = svcobj_new(&k_empty, name, NULL);
    }
    note_service(name);
    uint32_t h = session_new(o);
    if (!h) return R_OUT_OF_HANDLES;
    rs->move[rs->nmove++] = h;
    return RC_OK;
}

static uint32_t sm_register_service(SvcObj *self, IpcReq *rq, IpcResp *rs) {
    (void)self; (void)rs;
    char name[9] = {0}; uint64_t v = in_u64(rq, 0); memcpy(name, &v, 8);
    rt_missing("sm:RegisterService(%s) (o jogo quer ser servidor)", name);
    return R_NOT_IMPLEMENTED;
}

static const SvcCmd k_sm_cmds[] = {
    { 0, "RegisterClient", sm_register_client },
    { 1, "GetServiceHandle", sm_get_service },
    { 2, "RegisterService", sm_register_service },
};
static const SvcDef k_sm = { "sm:", k_sm_cmds, 3 };

// --- registro ---------------------------------------------------------------------------------------------------------------------
static const Reg k_reg[] = {
    { "sm:", &k_sm },
};

SvcObj *service_lookup(const char *name) {
    for (size_t i = 0; i < sizeof k_reg / sizeof k_reg[0]; i++)
        if (!strcmp(k_reg[i].name, name)) return svcobj_new(k_reg[i].def, name, NULL);
    return NULL;
}

void services_init(void) {}
