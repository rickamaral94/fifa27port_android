// Despacho dos svcs do Horizon. Os registradores de entrada e saída de cada svc são os da ABI pública (switchbrew: SVC): o resultado em
// x0, as saídas em x1.. . Um svc sem implementação é registrado como o primeiro ausente (e, com stop_at_missing, encerra o boot ali).
#include "rt.h"

#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/random.h>
#include <unistd.h>

static const char *const k_names[0x80] = {
    [0x01] = "SetHeapSize", [0x02] = "SetMemoryPermission", [0x03] = "SetMemoryAttribute", [0x04] = "MapMemory", [0x05] = "UnmapMemory",
    [0x06] = "QueryMemory", [0x07] = "ExitProcess", [0x08] = "CreateThread", [0x09] = "StartThread", [0x0A] = "ExitThread",
    [0x0B] = "SleepThread", [0x0C] = "GetThreadPriority", [0x0D] = "SetThreadPriority", [0x0E] = "GetThreadCoreMask",
    [0x0F] = "SetThreadCoreMask", [0x10] = "GetCurrentProcessorNumber", [0x11] = "SignalEvent", [0x12] = "ClearEvent",
    [0x13] = "MapSharedMemory", [0x14] = "UnmapSharedMemory", [0x15] = "CreateTransferMemory", [0x16] = "CloseHandle",
    [0x17] = "ResetSignal", [0x18] = "WaitSynchronization", [0x19] = "CancelSynchronization", [0x1A] = "ArbitrateLock",
    [0x1B] = "ArbitrateUnlock", [0x1C] = "WaitProcessWideKeyAtomic", [0x1D] = "SignalProcessWideKey", [0x1E] = "GetSystemTick",
    [0x1F] = "ConnectToNamedPort", [0x20] = "SendSyncRequestLight", [0x21] = "SendSyncRequest", [0x22] = "SendSyncRequestWithUserBuffer",
    [0x23] = "SendAsyncRequestWithUserBuffer", [0x24] = "GetProcessId", [0x25] = "GetThreadId", [0x26] = "Break",
    [0x27] = "OutputDebugString", [0x28] = "ReturnFromException", [0x29] = "GetInfo", [0x2A] = "FlushEntireDataCache",
    [0x2B] = "FlushDataCache", [0x2C] = "MapPhysicalMemory", [0x2D] = "UnmapPhysicalMemory", [0x2E] = "GetDebugFutureThreadInfo",
    [0x2F] = "GetLastThreadInfo", [0x30] = "GetResourceLimitLimitValue", [0x31] = "GetResourceLimitCurrentValue",
    [0x32] = "SetThreadActivity", [0x33] = "GetThreadContext3", [0x34] = "WaitForAddress", [0x35] = "SignalToAddress",
    [0x36] = "SynchronizePreemptionState", [0x37] = "GetResourceLimitPeakValue", [0x39] = "CreateIoPool", [0x3A] = "CreateIoRegion",
    [0x3C] = "KernelDebug", [0x3D] = "ChangeKernelTraceState", [0x40] = "CreateSession", [0x41] = "AcceptSession",
    [0x43] = "ReplyAndReceive", [0x45] = "CreateEvent", [0x48] = "MapPhysicalMemoryUnsafe", [0x4B] = "CreateCodeMemory",
    [0x4C] = "ControlCodeMemory", [0x51] = "MapTransferMemory", [0x52] = "UnmapTransferMemory", [0x5F] = "FlushProcessDataCache",
    [0x65] = "GetProcessList", [0x6F] = "GetSystemInfo", [0x73] = "SetProcessMemoryPermission", [0x77] = "MapProcessCodeMemory",
};
const char *svc_name(unsigned n) { return n < 0x80 && k_names[n] ? k_names[n] : "?"; }

static uint64_t tick(void) { uint64_t v; __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v)); return v; }

#define APP_POOL      0xCD500000ull     // memória do aplicativo que o NPDM do FC 27 pede
#define SYS_RESOURCE  0x600000ull

static uint32_t get_info(uint64_t *out, uint32_t id0, uint32_t handle, uint64_t id1) {
    (void)handle;
    switch (id0) {
    case 0: *out = 0x7; return RC_OK;                                    // núcleos 0-2 (aplicativo)
    case 1: *out = 0xFFFFFFFFFFFFFFFFull >> 4; return RC_OK;            // prioridades permitidas
    case 2: *out = g_rt.alias_base; return RC_OK;
    case 3: *out = g_rt.alias_size; return RC_OK;
    case 4: *out = g_rt.heap_base; return RC_OK;
    case 5: *out = g_rt.heap_size; return RC_OK;
    case 6: *out = APP_POOL; return RC_OK;
    case 7: *out = g_rt.heap_cur + (g_rt.code_next - g_rt.code_base); return RC_OK;
    case 8: *out = 0; return RC_OK;                                      // sem depurador
    case 9: *out = 0; return RC_OK;                                      // limite de recursos: nenhum handle
    case 10: *out = 0; return RC_OK;
    case 11: if (id1 > 3) return R_INVALID_ENUM; if (getrandom(out, 8, 0) != 8) *out = tick() * 0x9E3779B97F4A7C15ull; return RC_OK;
    case 12: *out = g_rt.as_base; return RC_OK;                          // região ASLR
    case 13: *out = g_rt.as_size; return RC_OK;
    case 14: *out = g_rt.stack_base; return RC_OK;
    case 15: *out = g_rt.stack_size; return RC_OK;
    case 16: *out = SYS_RESOURCE; return RC_OK;
    case 17: *out = 0; return RC_OK;
    case 18: *out = 0x0100C49025D3E000ull; return RC_OK;                 // ProgramId
    case 20: *out = 0; return RC_OK;                                     // UserExceptionContextAddress
    case 21: *out = APP_POOL - SYS_RESOURCE; return RC_OK;
    case 22: *out = g_rt.heap_cur + (g_rt.code_next - g_rt.code_base); return RC_OK;
    case 23: *out = 1; return RC_OK;                                     // IsApplication
    case 24: *out = 96; return RC_OK;                                    // FreeThreadCount
    case 25: *out = 0; return RC_OK;                                     // ThreadTickCount
    case 26: *out = 1; return RC_OK;                                     // IsSvcPermitted
    case 28: *out = 0; return RC_OK;                                     // AliasRegionExtraSize
    case 0xF0000002u: *out = 0; return RC_OK;
    }
    rt_missing("svc GetInfo tipo %u (subtipo 0x%llx)", id0, (unsigned long long)id1);
    return R_INVALID_ENUM;
}

static uint32_t connect_port(uint32_t *out, uint64_t name_ptr) {
    if (!guest_ptr_ok(name_ptr, 1)) return R_INVALID_POINTER;
    char name[16] = {0};
    memcpy(name, (void *)(uintptr_t)name_ptr, 12);
    SvcObj *o = service_lookup(name);
    if (!o) { rt_missing("porta nomeada \"%s\"", name); return R_NOT_FOUND; }
    *out = session_new(o);
    rt_milestone("conectou à porta %s", name);
    return *out ? RC_OK : R_OUT_OF_HANDLES;
}

static uint32_t create_thread(uint32_t *out, uint64_t entry, uint64_t arg, uint64_t stack, int32_t prio, int32_t core) {
    if (prio < 0 || prio > 63) return R_INVALID_PRIORITY;
    if (core < -2 || core > 3) return R_INVALID_CORE;
    KThread *t = thread_create(entry, arg, stack, prio, core, "guest");
    if (!t) return R_OUT_OF_MEMORY;
    *out = t->handle;
    return RC_OK;
}

static KThread *thread_of(uint32_t h) { KHandle *k = k_handle_get(h); return k && k->type == KO_THREAD ? k->obj : NULL; }
static KEvent *event_of(uint32_t h, int need_write) {
    KHandle *k = k_handle_get(h);
    if (!k) return NULL;
    if (k->type == KO_EVENT_W || (!need_write && k->type == KO_EVENT_R)) return k->obj;
    return NULL;
}

static void debug_string(uint64_t p, uint64_t n) {
    if (n > 4096) n = 4096;
    if (!guest_ptr_ok(p, n)) return;
    char buf[4100]; memcpy(buf, (void *)(uintptr_t)p, n); buf[n] = 0;
    while (n && (buf[n - 1] == '\n' || buf[n - 1] == '\r')) buf[--n] = 0;
    rt_log("guest: %s", buf);
}

void fc27_svc_dispatch(KThread *t, uint32_t n) {
    uint64_t *x = t->ctx.x;
    rt_park_if_done();
    g_rt.svc_count[n & 0xFF]++;
    if (g_rt.res) g_rt.res->svc_calls++;
    uint32_t rc = RC_OK;
    switch (n) {
    case 0x01: rc = svc_set_heap_size(x[1], &x[1]); break;
    case 0x02: rc = svc_set_memory_permission(x[0], x[1], (uint32_t)x[2]); break;
    case 0x03: rc = svc_set_memory_attribute(x[0], x[1], (uint32_t)x[2], (uint32_t)x[3]); break;
    case 0x04: rc = svc_map_memory(x[0], x[1], x[2]); break;
    case 0x05: rc = svc_unmap_memory(x[0], x[1], x[2]); break;
    case 0x06: rc = svc_query_memory(x[0], x[2]); x[1] = 0; break;
    case 0x07: rt_stop(FC27RT_EXITED, "ExitProcess");
    case 0x08: { uint32_t h = 0; rc = create_thread(&h, x[1], x[2], x[3], (int32_t)x[4], (int32_t)x[5]); x[1] = h; break; }
    case 0x09: { KThread *o = thread_of((uint32_t)x[0]); if (!o) rc = R_INVALID_HANDLE; else if (o->started) rc = R_INVALID_STATE; else rc = thread_start(o) ? KR(103) : RC_OK; break; }
    case 0x0A: thread_exit_current();
    case 0x0B: rc = svc_sleep_thread((int64_t)x[0]); break;
    case 0x0C: { KThread *o = thread_of((uint32_t)x[1]); if (!o) rc = R_INVALID_HANDLE; else x[1] = (uint64_t)o->prio; break; }
    case 0x0D: { KThread *o = thread_of((uint32_t)x[0]); if (!o) rc = R_INVALID_HANDLE; else if ((int32_t)x[1] < 0 || (int32_t)x[1] > 63) rc = R_INVALID_PRIORITY; else o->prio = (int)x[1]; break; }
    case 0x0E: { KThread *o = thread_of((uint32_t)x[2]); if (!o) rc = R_INVALID_HANDLE; else { x[1] = (uint64_t)(o->core < 0 ? 0 : o->core); x[2] = 0x7; } break; }
    case 0x0F: { KThread *o = thread_of((uint32_t)x[0]); if (!o) rc = R_INVALID_HANDLE; else if ((int32_t)x[1] >= 0) o->core = (int)x[1]; break; }
    case 0x10: { int cpu = sched_getcpu(); x[0] = (uint64_t)(cpu < 0 ? 0 : cpu % 3); return; }
    case 0x11: { KEvent *e = event_of((uint32_t)x[0], 1); if (!e) rc = R_INVALID_HANDLE; else event_signal(e); break; }
    case 0x12: { KEvent *e = event_of((uint32_t)x[0], 0); if (!e) rc = R_INVALID_HANDLE; else e->signaled = 0; break; }
    case 0x15: {
        KTmem *m = calloc(1, sizeof *m); m->addr = x[1]; m->size = x[2]; m->perm = (uint32_t)x[3];
        pthread_mutex_lock(&g_rt.k); uint32_t h = k_handle_new(KO_TMEM, m); pthread_mutex_unlock(&g_rt.k);
        x[1] = h; rc = h ? RC_OK : R_OUT_OF_HANDLES; break;
    }
    case 0x16: pthread_mutex_lock(&g_rt.k); rc = k_handle_close((uint32_t)x[0]) ? R_INVALID_HANDLE : RC_OK; pthread_mutex_unlock(&g_rt.k); break;
    case 0x17: { KEvent *e = event_of((uint32_t)x[0], 0); if (!e) rc = R_INVALID_HANDLE; else if (!e->signaled) rc = R_INVALID_STATE; else e->signaled = 0; break; }
    case 0x18: { int32_t idx = -1; rc = svc_wait_sync(&idx, x[1], (int32_t)x[2], (int64_t)x[3]); x[1] = (uint64_t)(int64_t)idx; break; }
    case 0x19: rc = svc_cancel_sync((uint32_t)x[0]); break;
    case 0x1A: rc = svc_arbitrate_lock((uint32_t)x[0], x[1], (uint32_t)x[2]); break;
    case 0x1B: rc = svc_arbitrate_unlock(x[0]); break;
    case 0x1C: rc = svc_wait_cv(x[0], x[1], (uint32_t)x[2], (int64_t)x[3]); break;
    case 0x1D: rc = svc_signal_cv(x[0], (int32_t)x[1]); break;
    case 0x1E: x[0] = tick(); return;
    case 0x1F: { uint32_t h = 0; rc = connect_port(&h, x[1]); x[1] = h; break; }
    case 0x21: rc = ipc_send_sync((uint32_t)x[0], (uint64_t)(uintptr_t)t->tls, 0x100); break;
    case 0x22: rc = ipc_send_sync((uint32_t)x[2], x[0], x[1]); break;
    case 0x24: x[1] = 0x51; break;                                      // GetProcessId
    case 0x25: { KThread *o = thread_of((uint32_t)x[1]); if (!o) rc = R_INVALID_HANDLE; else x[1] = o->id; break; }
    case 0x26: {
        uint32_t reason = (uint32_t)x[0];
        if (reason & 0x80000000u) { rt_log("svcBreak de notificação (0x%x)", reason); break; }
        char w[96]; rt_where(x[30], w, sizeof w);
        rt_stop(FC27RT_GUEST_BREAK, "svcBreak(0x%x, 0x%llx, 0x%llx) chamado de %s", reason, (unsigned long long)x[1], (unsigned long long)x[2], w);
    }
    case 0x27: debug_string(x[0], x[1]); break;
    case 0x28: { char w[96]; rt_where(x[30], w, sizeof w); rt_stop(FC27RT_GUEST_BREAK, "ReturnFromException(0x%llx) em %s", (unsigned long long)x[0], w); }
    case 0x29: rc = get_info(&x[1], (uint32_t)x[1], (uint32_t)x[2], x[3]); break;
    case 0x2A: case 0x2B: case 0x36: break;
    case 0x2C: rc = svc_map_physical(x[0], x[1]); break;
    case 0x2D: rc = svc_unmap_physical(x[0], x[1]); break;
    case 0x30: case 0x31: case 0x37: x[1] = 0; break;
    case 0x32: break;                                                    // SetThreadActivity: sem efeito (sem pausar threads)
    case 0x34: rc = svc_wait_for_address(x[0], (uint32_t)x[1], (int32_t)x[2], (int64_t)x[3]); break;
    case 0x35: rc = svc_signal_to_address(x[0], (uint32_t)x[1], (int32_t)x[2], (int32_t)x[3]); break;
    case 0x45: { uint32_t wh = 0, rh = 0; event_new("guest", &wh, &rh); x[1] = wh; x[2] = rh; break; }
    default:
        rt_missing("svc 0x%02x %s", n, svc_name(n));
        rc = R_NOT_IMPLEMENTED;
        break;
    }
    x[0] = rc;
    if (g_rt.trace) rt_log("svc 0x%02x %s -> 0x%x (x1=0x%llx)", n, svc_name(n), rc, (unsigned long long)x[1]);
}
