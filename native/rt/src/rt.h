// Interno do fc27rt: thread do guest, kernel (handles, memória, sincronização), IPC e serviços.
#ifndef FC27RT_INTERNAL_H
#define FC27RT_INTERNAL_H
#include "fc27rt.h"
#include "fx.h"

#include <pthread.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// ---- resultados do Horizon (módulo 1 = kernel) -------------------------------------------------------------------------------
#define RC_OK                 0u
#define KR(desc)             (1u | ((uint32_t)(desc) << 9))
#define R_INVALID_SIZE       KR(101)
#define R_INVALID_ADDRESS    KR(102)
#define R_OUT_OF_MEMORY      KR(104)
#define R_OUT_OF_HANDLES     KR(105)
#define R_INVALID_MEMSTATE   KR(106)
#define R_INVALID_PERM       KR(108)
#define R_INVALID_REGION     KR(110)
#define R_INVALID_PRIORITY   KR(112)
#define R_INVALID_CORE       KR(113)
#define R_INVALID_HANDLE     KR(114)
#define R_INVALID_POINTER    KR(115)
#define R_TIMED_OUT          KR(117)
#define R_CANCELLED          KR(118)
#define R_OUT_OF_RANGE       KR(119)
#define R_INVALID_ENUM       KR(120)
#define R_NOT_FOUND          KR(121)
#define R_INVALID_STATE      KR(125)
#define R_NOT_IMPLEMENTED    KR(33)
#define R_SESSION_CLOSED     KR(123)

// ---- thread do guest ----------------------------------------------------------------------------------------------------------
// Layout fixo, usado pelo entry.S e pelos stubs do .fx: região TLS do guest (0x200) e o contexto logo depois.
typedef struct GuestCtx {
    uint64_t x[32];          // 0x000: x0..x30; x[31] = sp do guest
    uint64_t nzcv, fpsr, fpcr, utls;          // 0x100
    uint64_t host_sp, host_x18, save19, save30;   // 0x120
    uint8_t  q[32][16];      // 0x140
} GuestCtx;

typedef struct KThread KThread;
struct KThread {
    uint8_t tls[FX_GUEST_TLS_SIZE];
    GuestCtx ctx;
    // ---- só C daqui em diante
    uint32_t handle;         // handle do objeto thread na tabela
    uint64_t id;
    uint64_t entry, arg, stack_top;
    int prio, core;
    pthread_t pt;
    pthread_cond_t cv;       // cada thread dorme na própria variável
    int started, exited, cancel;
    // espera em andamento (sob g_k)
    int wait_kind;           // 0 nenhuma, 1 sync, 2 mutex (ArbitrateLock), 3 condvar, 4 address
    uint64_t wait_addr, wait_cv;
    uint32_t wait_tag;
    int woken; uint32_t wake_result; int wake_index;
    KThread *next_waiter;    // fila de quem espera o mesmo endereço
    sigjmp_buf exit_jmp;
    uint64_t trap_resume;    // svc emulado por trap: para onde voltar
    char name[32];
};
_Static_assert(offsetof(KThread, ctx) == FX_CTX_OFF, "contexto em TLS+0x200");
_Static_assert(offsetof(GuestCtx, utls) == FX_CTX_UTLS, "utls");
_Static_assert(offsetof(GuestCtx, host_sp) == 0x120, "host_sp");
_Static_assert(offsetof(GuestCtx, q) == 0x140, "q");

// ---- objetos e handles ----------------------------------------------------------------------------------------------------------
enum { KO_NONE, KO_THREAD, KO_EVENT_R, KO_EVENT_W, KO_SESSION, KO_SHMEM, KO_TMEM, KO_PROCESS, KO_RESLIMIT };
typedef struct KEvent { int signaled; int refs; int autoclear; char name[48]; } KEvent;
typedef struct SvcObj SvcObj;
typedef struct KSession {
    SvcObj *obj;             // o objeto do serviço (sessão comum) ou o objeto 1 do domínio
    int is_domain;
    SvcObj *domain[64];      // ids 1..64
    int refs;
} KSession;
typedef struct KShmem { int fd; uint64_t size; void *host; int refs; } KShmem;
typedef struct KTmem { uint64_t addr, size; uint32_t perm; int refs; } KTmem;
typedef struct KHandle { int type; void *obj; } KHandle;

#define PSEUDO_THREAD  0xFFFF8000u
#define PSEUDO_PROCESS 0xFFFF8001u
uint32_t k_handle_new(int type, void *obj);
KHandle *k_handle_get(uint32_t h);
int k_handle_close(uint32_t h);
KThread *k_current(void);

// ---- estado global ------------------------------------------------------------------------------------------------------------------
typedef struct FxModule { char name[32]; uint64_t base, image_size, mod_base, text_size, mod_size; FxTrap *traps; uint32_t ntraps; uint8_t build_id[32]; } FxModule;
typedef struct Rt {
    Fc27RtConfig cfg;
    Fc27RtResult *res;
    pthread_mutex_t k;               // trava global do kernel
    pthread_cond_t done_cv;
    int done;
    // espaço de endereços
    uint64_t as_base, as_size;
    uint64_t code_base, code_size, heap_base, heap_size, alias_base, alias_size, stack_base, stack_size;
    uint64_t heap_cur;
    int heap_fd;
    uint64_t code_next;
    FxModule mods[16]; int nmods;
    uint64_t total_mem;
    uint64_t next_thread_id;
    int nthreads;
    uint32_t main_handle;
    int trace;                       // FC27RT_TRACE=1: cada svc no log
    // estatísticas
    uint64_t svc_count[256];
    char missing_seen[64][64]; int nmissing_seen;
} Rt;
extern Rt g_rt;

// ---- log, marcos e paradas --------------------------------------------------------------------------------------------------------
void rt_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void rt_milestone(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
// Registra o primeiro ausente; com stop_at_missing encerra o processo do guest (não volta). Sem, devolve para o chamador seguir.
void rt_missing(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void rt_stop(int status, const char *fmt, ...) __attribute__((format(printf, 2, 3), noreturn));
void rt_where(uint64_t pc, char *out, size_t cap);   // "main+0x1234"
void rt_log_open(const char *path);
void rt_log_close(void);
void rt_finish(int status, const char *why);      // marca o fim (o primeiro vale) e acorda o boot
int rt_is_done(void);
int rt_wait_done(uint32_t timeout_ms);
void rt_park_if_done(void);
// sinais (trap.c)
int trap_install(void);
void trap_thread_init(void);                      // pilha alternativa de sinais da thread

// ---- memória ------------------------------------------------------------------------------------------------------------------------
int mem_init(uint64_t reserve);
void mem_set(uint64_t addr, uint64_t size, uint32_t state, uint32_t perm, uint32_t attr);
uint32_t svc_query_memory(uint64_t info_ptr, uint64_t addr);
uint32_t svc_set_heap_size(uint64_t size, uint64_t *out);
uint32_t svc_set_memory_permission(uint64_t addr, uint64_t size, uint32_t perm);
uint32_t svc_set_memory_attribute(uint64_t addr, uint64_t size, uint32_t mask, uint32_t attr);
uint32_t svc_map_memory(uint64_t dst, uint64_t src, uint64_t size);
uint32_t svc_unmap_memory(uint64_t dst, uint64_t src, uint64_t size);
uint32_t svc_map_physical(uint64_t addr, uint64_t size);
uint32_t svc_unmap_physical(uint64_t addr, uint64_t size);
uint64_t mem_alloc_region(uint64_t size, uint32_t state, uint32_t perm);   // um pedaço do code region (carregador, TLS)
int guest_ptr_ok(uint64_t addr, uint64_t size);
// MemoryState (byte baixo, como o svc::MemoryInfo devolve)
enum { MS_FREE = 0, MS_IO = 1, MS_STATIC = 2, MS_CODE = 3, MS_CODEDATA = 4, MS_NORMAL = 5, MS_SHARED = 6, MS_ALIAS = 7, MS_ALIASCODE = 8,
       MS_ALIASCODEDATA = 9, MS_IPC = 10, MS_STACK = 11, MS_THREADLOCAL = 12, MS_TRANSFERED = 13, MS_SHAREDTRANSFERED = 14,
       MS_SHAREDCODE = 15, MS_INACCESSIBLE = 16 };

// ---- carregador ------------------------------------------------------------------------------------------------------------------
int fx_load(const char *path, FxModule *m, char *err, size_t cap);
const FxTrap *fx_find_trap(const FxModule *m, uint32_t text_off);

// ---- threads e sincronização --------------------------------------------------------------------------------------------------
KThread *thread_create(uint64_t entry, uint64_t arg, uint64_t stack_top, int prio, int core, const char *name);
int thread_start(KThread *t);
void thread_exit_current(void) __attribute__((noreturn));
uint32_t svc_wait_sync(int32_t *out_index, uint64_t handles_ptr, int32_t count, int64_t timeout);
uint32_t svc_cancel_sync(uint32_t h);
uint32_t svc_arbitrate_lock(uint32_t owner, uint64_t addr, uint32_t tag);
uint32_t svc_arbitrate_unlock(uint64_t addr);
uint32_t svc_wait_cv(uint64_t mutex, uint64_t cv, uint32_t tag, int64_t timeout);
uint32_t svc_signal_cv(uint64_t cv, int32_t count);
uint32_t svc_wait_for_address(uint64_t addr, uint32_t type, int32_t value, int64_t timeout);
uint32_t svc_signal_to_address(uint64_t addr, uint32_t type, int32_t value, int32_t count);
uint32_t svc_sleep_thread(int64_t ns);
KEvent *event_new(const char *name, uint32_t *wh, uint32_t *rh);
void event_signal(KEvent *e);
void k_wake_all_sync(void);     // sob g_rt.k: algo ficou sinalizado

// ---- IPC e serviços ------------------------------------------------------------------------------------------------------------
typedef struct IpcBuf { uint64_t addr, size; int index; } IpcBuf;
typedef struct IpcReq {
    int type;                 // 4/6 pedido, 5/7 controle, 2 fechar, >= 16 TIPC
    uint32_t cmd;
    int has_pid; uint64_t pid;
    int ncopy, nmove; uint32_t copy[8], move[8];
    int nx, na, nb, nw, nc; IpcBuf x[16], a[16], b[16], w[16], c[16];
    const uint8_t *data; uint32_t data_size;   // argumentos (depois do cabeçalho CMIF)
    uint32_t object_id;       // domínio
    int domain_cmd;
    int nin_objects; uint32_t in_objects[8];
} IpcReq;
typedef struct IpcResp {
    uint32_t result;
    uint8_t data[0x100]; uint32_t data_size;
    int ncopy, nmove; uint32_t copy[8], move[8];
    int nobjects; SvcObj *objects[8];         // interfaces devolvidas (o ipc.c vira handle ou id de domínio)
    int ndomain_ids; uint32_t domain_ids[8];
} IpcResp;
typedef uint32_t (*SvcCmdFn)(SvcObj *self, IpcReq *rq, IpcResp *rs);
typedef struct SvcCmd { uint32_t id; const char *name; SvcCmdFn fn; } SvcCmd;
typedef struct SvcDef { const char *name; const SvcCmd *cmds; int ncmds; } SvcDef;
struct SvcObj { const SvcDef *def; void *state; char name[64]; int refs; };
SvcObj *svcobj_new(const SvcDef *def, const char *name, void *state);
uint32_t ipc_send_sync(uint32_t session_handle, uint64_t msg_addr, uint64_t msg_size);
uint32_t session_new(SvcObj *obj);
// argumentos e respostas
static inline void out_put(IpcResp *rs, const void *p, uint32_t n) { if (rs->data_size + n <= sizeof rs->data) { memcpy(rs->data + rs->data_size, p, n); rs->data_size += n; } }
static inline uint64_t in_u64(const IpcReq *rq, uint32_t off) { uint64_t v = 0; if (off + 8 <= rq->data_size) memcpy(&v, rq->data + off, 8); return v; }
static inline uint32_t in_u32(const IpcReq *rq, uint32_t off) { uint32_t v = 0; if (off + 4 <= rq->data_size) memcpy(&v, rq->data + off, 4); return v; }
// os serviços (services.c)
SvcObj *service_lookup(const char *name);
void services_init(void);

#endif
