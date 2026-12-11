// IPC do Horizon do lado do cliente que o jogo usa (svcSendSyncRequest): mensagem HIPC na região TLS da thread, com CMIF (pedidos,
// controle, domínios) ou TIPC (o sm: desde o firmware 13). Os serviços são objetos do runtime chamados direto: o pedido é decodificado, o
// comando roda e a resposta é escrita de volta no mesmo buffer, como o kernel faria depois da resposta do servidor.
// Formatos conforme a documentação pública (switchbrew: IPC Marshalling, HIPC, CMIF, TIPC).
#include "rt.h"

#include <stdio.h>
#include <stdlib.h>

#define SFCI 0x49434653u
#define SFCO 0x4F434653u

SvcObj *svcobj_new(const SvcDef *def, const char *name, void *state) {
    SvcObj *o = calloc(1, sizeof *o);
    o->def = def; o->state = state; o->refs = 1;
    snprintf(o->name, sizeof o->name, "%s", name ? name : def->name);
    return o;
}

uint32_t session_new(SvcObj *obj) {
    KSession *s = calloc(1, sizeof *s);
    s->obj = obj; s->refs = 1;
    pthread_mutex_lock(&g_rt.k);
    uint32_t h = k_handle_new(KO_SESSION, s);
    pthread_mutex_unlock(&g_rt.k);
    return h;
}

static uint32_t rd(const uint8_t *b, int w) { uint32_t v; memcpy(&v, b + 4 * w, 4); return v; }
static void wr(uint8_t *b, int w, uint32_t v) { memcpy(b + 4 * w, &v, 4); }

static int parse(uint8_t *buf, uint64_t size, IpcReq *rq, int domain, uint32_t *payload_words_out) {
    memset(rq, 0, sizeof *rq);
    uint32_t w0 = rd(buf, 0), w1 = rd(buf, 1);
    rq->type = (int)(w0 & 0xFFFF);
    rq->nx = (w0 >> 16) & 0xF; rq->na = (w0 >> 20) & 0xF; rq->nb = (w0 >> 24) & 0xF; rq->nw = (w0 >> 28) & 0xF;
    uint32_t ndata = w1 & 0x3FF, cmode = (w1 >> 10) & 0xF, cofs = (w1 >> 20) & 0x7FF;
    int i = 2;
    if (w1 >> 31) {
        uint32_t sp = rd(buf, i++);
        rq->has_pid = sp & 1; rq->ncopy = (int)((sp >> 1) & 0xF); rq->nmove = (int)((sp >> 5) & 0xF);
        if (rq->ncopy > 8 || rq->nmove > 8) return -1;
        if (rq->has_pid) { rq->pid = rd(buf, i) | (uint64_t)rd(buf, i + 1) << 32; i += 2; }
        for (int k = 0; k < rq->ncopy; k++) rq->copy[k] = rd(buf, i++);
        for (int k = 0; k < rq->nmove; k++) rq->move[k] = rd(buf, i++);
    }
    for (int k = 0; k < rq->nx; k++) {
        uint32_t a = rd(buf, i), b = rd(buf, i + 1); i += 2;
        rq->x[k].addr = b | ((uint64_t)((a >> 12) & 0xF) << 32) | ((uint64_t)((a >> 6) & 0x7) << 36);
        rq->x[k].size = a >> 16;
        rq->x[k].index = (int)((a & 0x3F) | ((a >> 9) & 0x7) << 6);
    }
    IpcBuf *lists[3] = { rq->a, rq->b, rq->w }; int counts[3] = { rq->na, rq->nb, rq->nw };
    for (int l = 0; l < 3; l++)
        for (int k = 0; k < counts[l]; k++) {
            uint32_t s0 = rd(buf, i), a0 = rd(buf, i + 1), m = rd(buf, i + 2); i += 3;
            lists[l][k].addr = a0 | ((uint64_t)((m >> 28) & 0xF) << 32) | ((uint64_t)((m >> 2) & 0x7) << 36);
            lists[l][k].size = s0 | ((uint64_t)((m >> 24) & 0xF) << 32);
            lists[l][k].index = (int)(m & 3);
        }
    uint8_t *raw = buf + 4 * i;
    uint32_t raw_bytes = ndata * 4;
    if ((uint64_t)(raw - buf) + raw_bytes > size) return -1;
    int cstart = cofs ? (int)cofs : i + (int)ndata;
    int nc = cmode == 0 || cmode == 1 ? 0 : cmode == 2 ? 1 : (int)cmode - 2;
    if (nc > 16) nc = 16;
    for (int k = 0; k < nc; k++) {
        uint32_t a = rd(buf, cstart + 2 * k), b = rd(buf, cstart + 2 * k + 1);
        rq->c[k].addr = a | ((uint64_t)(b & 0xFFFF) << 32); rq->c[k].size = b >> 16;
    }
    rq->nc = nc;
    if (rq->type >= 16 || rq->type == 15) {   // TIPC: sem CMIF, sem alinhamento
        rq->cmd = rq->type >= 16 ? (uint32_t)rq->type - 16 : 0;
        rq->data = raw; rq->data_size = raw_bytes;
        return 0;
    }
    uint8_t *p = (uint8_t *)(((uintptr_t)raw + 15) & ~(uintptr_t)15);
    uint32_t pad = (uint32_t)(p - raw);
    if (raw_bytes < pad) { rq->data = p; rq->data_size = 0; return 0; }
    uint32_t avail = raw_bytes - pad;
    if (domain && (rq->type == 4 || rq->type == 6)) {
        if (avail < 16) return -1;
        rq->domain_cmd = p[0];
        rq->nin_objects = p[1] > 8 ? 8 : p[1];
        uint16_t dsize; memcpy(&dsize, p + 2, 2);
        memcpy(&rq->object_id, p + 4, 4);
        p += 16; avail -= 16;
        if (dsize > avail) dsize = (uint16_t)avail;
        for (int k = 0; k < rq->nin_objects && dsize + 4u * (k + 1) <= avail; k++) memcpy(&rq->in_objects[k], p + dsize + 4 * k, 4);
        avail = dsize;
    }
    if (rq->type != 2 && avail >= 16) {
        uint32_t magic; memcpy(&magic, p, 4);
        if (magic != SFCI && !(rq->domain_cmd == 2)) rt_log("IPC: cabeçalho CMIF sem SFCI (0x%08x)", magic);
        memcpy(&rq->cmd, p + 8, 4);
        rq->data = p + 16; rq->data_size = avail - 16;
    } else { rq->data = p; rq->data_size = 0; }
    *payload_words_out = ndata;
    return 0;
}

static void write_resp(uint8_t *buf, const IpcReq *rq, const IpcResp *rs, int domain) {
    uint8_t tmp[0x300];
    memset(tmp, 0, sizeof tmp);
    int i = 2;
    int special = rs->ncopy || rs->nmove;
    if (special) {
        wr(tmp, i++, (uint32_t)(rs->ncopy << 1 | rs->nmove << 5));
        for (int k = 0; k < rs->ncopy; k++) wr(tmp, i++, rs->copy[k]);
        for (int k = 0; k < rs->nmove; k++) wr(tmp, i++, rs->move[k]);
    }
    uint32_t words;
    if (rq->type >= 16) {                       // TIPC: resultado e dados logo depois, sem alinhamento
        wr(tmp, i, rs->result);
        memcpy(tmp + 4 * (i + 1), rs->data, rs->data_size);
        words = 1 + (rs->data_size + 3) / 4;
    } else {
        // o cliente alinha o começo dos dados a 16 bytes pelo endereço real do buffer
        uintptr_t start = (uintptr_t)(buf + 4 * i);
        uint32_t pad = (uint32_t)((((start + 15) & ~(uintptr_t)15)) - start);
        uint8_t *p = tmp + 4 * i + pad, *q = p;
        if (domain) { uint32_t n = (uint32_t)rs->ndomain_ids; memcpy(q, &n, 4); q += 16; }
        uint32_t hdr[4] = { SFCO, 0, rs->result, 0 };
        memcpy(q, hdr, 16); q += 16;
        memcpy(q, rs->data, rs->data_size); q += rs->data_size;
        if (domain) for (int k = 0; k < rs->ndomain_ids; k++) { memcpy(q, &rs->domain_ids[k], 4); q += 4; }
        words = (uint32_t)(16 + (q - p) + 3) / 4;   // 16: a folga de alinhamento que o cliente reserva
    }
    wr(tmp, 0, 0);
    wr(tmp, 1, (words & 0x3FF) | (special ? 0x80000000u : 0));
    memcpy(buf, tmp, 0x100);
}

uint32_t ipc_send_sync(uint32_t handle, uint64_t msg_addr, uint64_t msg_size) {
    if (g_rt.res) g_rt.res->ipc_calls++;
    if (msg_size < 0x100 || !guest_ptr_ok(msg_addr, 0x100)) return R_INVALID_POINTER;
    pthread_mutex_lock(&g_rt.k);
    KHandle *h = k_handle_get(handle);
    KSession *s = h && h->type == KO_SESSION ? h->obj : NULL;
    pthread_mutex_unlock(&g_rt.k);
    if (!s) return R_INVALID_HANDLE;
    uint8_t *buf = (uint8_t *)(uintptr_t)msg_addr;
    IpcReq rq; uint32_t words = 0;
    if (parse(buf, 0x100, &rq, s->is_domain, &words)) { rt_log("IPC: mensagem malformada para %s", s->obj->name); return R_INVALID_POINTER; }
    IpcResp rs; memset(&rs, 0, sizeof rs);
    if (rq.type == 2 || rq.type == 15) {        // fechar a sessão
        pthread_mutex_lock(&g_rt.k); k_handle_close(handle); pthread_mutex_unlock(&g_rt.k);
        return RC_OK;
    }
    SvcObj *target = s->obj;
    if (s->is_domain && (rq.type == 4 || rq.type == 6)) {
        if (rq.object_id < 1 || rq.object_id > 64 || !s->domain[rq.object_id - 1]) { rt_log("IPC: objeto %u inexistente no domínio de %s", rq.object_id, s->obj->name); return R_INVALID_HANDLE; }
        target = s->domain[rq.object_id - 1];
        if (rq.domain_cmd == 2) { s->domain[rq.object_id - 1] = NULL; rs.result = 0; write_resp(buf, &rq, &rs, 1); return RC_OK; }
    }
    if (rq.type == 5 || rq.type == 7) {         // controle
        switch (rq.cmd) {
        case 0:                                 // ConvertCurrentObjectToDomain
            s->is_domain = 1; s->domain[0] = s->obj;
            { uint32_t id = 1; out_put(&rs, &id, 4); }
            break;
        case 1: rt_missing("IPC controle CopyFromCurrentDomain (%s)", s->obj->name); rs.result = R_NOT_IMPLEMENTED; break;
        case 2: case 4:                         // CloneCurrentObject(Ex)
            rs.move[rs.nmove++] = session_new(target);
            break;
        case 3: { uint16_t sz = 0x8000; out_put(&rs, &sz, 2); break; }   // QueryPointerBufferSize
        default: rt_missing("IPC controle %u (%s)", rq.cmd, s->obj->name); rs.result = R_NOT_IMPLEMENTED; break;
        }
        write_resp(buf, &rq, &rs, 0);
        return RC_OK;
    }
    // pedido
    const SvcCmd *c = NULL;
    for (int k = 0; k < target->def->ncmds; k++) if (target->def->cmds[k].id == rq.cmd) { c = &target->def->cmds[k]; break; }
    if (!c) {
        rt_missing("%s cmd %u", target->name, rq.cmd);
        rs.result = R_NOT_IMPLEMENTED;
    } else {
        rs.result = c->fn(target, &rq, &rs);
    }
    // interfaces devolvidas
    for (int k = 0; k < rs.nobjects; k++) {
        if (s->is_domain) {
            int slot = -1;
            for (int d = 0; d < 64; d++) if (!s->domain[d]) { slot = d; break; }
            if (slot < 0) { rs.result = R_OUT_OF_HANDLES; break; }
            s->domain[slot] = rs.objects[k];
            rs.domain_ids[rs.ndomain_ids++] = (uint32_t)slot + 1;
        } else {
            rs.move[rs.nmove++] = session_new(rs.objects[k]);
        }
    }
    write_resp(buf, &rq, &rs, s->is_domain && (rq.type == 4 || rq.type == 6));
    return RC_OK;
}
