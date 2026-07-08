/*
 * Computer Architecture - Prof. Onur Mutlu, ETH Zurich (Fall 2022)
 * Lab 2: Memory Hierarchy (unified L2 cache + DRAM main memory)
 *
 * Cycle-accurate model of a unified L2 cache with 16 MSHRs backed by an
 * open-row FR-FCFS DRAM controller. See memsys.h for the interface and the
 * handout for the exact timing/organisation. Our own implementation.
 */

#include "memsys.h"
#include <stdlib.h>
#include <string.h>
#include <assert.h>
#include <stdio.h>

/* ---- global clock (memory-system local cycle counter) ------------------- */
static uint64_t mclk;

/* ================= DRAM model =========================================== */
/*
 * Organisation (handout): 1 channel, 1 rank, 8 banks; each bank has 64K rows
 * of 8 KB. bank index = addr[7:5], row index = addr[31:16].
 * A request's commands depend on the bank's row-buffer state:
 *   Row hit      : RD/WR
 *   Row miss     : ACT, RD/WR              (empty row buffer)
 *   Row conflict : PRE, ACT, RD/WR         (different row open)
 * Each command uses the cmd/addr bus for 4 cycles and makes the bank busy for
 * 100 cycles; 100 cycles after a RD/WR the data bus is used for 50 cycles.
 *
 * We model schedulability with resource reservations: the cmd/addr bus and the
 * data bus each expose free/busy intervals, and each bank exposes a free-time.
 * A request is schedulable at cycle `mclk` iff every command in its sequence
 * can be placed without overlapping a reserved interval on the resources it
 * needs.
 */

static inline int bank_of(uint32_t addr) { return (addr >> 5) & (DRAM_BANKS - 1); }
static inline uint32_t row_of(uint32_t addr) { return (addr >> 16); }

/* Reservation set: we keep, per resource, a sorted list of [start,end) busy
 * intervals. For our small in-order workloads the queues are short, so a
 * simple linear scan is more than fast enough. */
typedef struct Interval { uint64_t start, end; struct Interval *next; } Interval;

static Interval *cmdbus_res;   /* command/address bus reservations */
static Interval *databus_res;  /* data bus reservations            */
static Interval *bank_res[DRAM_BANKS];

/* per-bank open-row tracking (-1 == closed / no row open) */
static long bank_open_row[DRAM_BANKS];

static int interval_free(Interval *list, uint64_t s, uint64_t e)
{
    for (Interval *it = list; it; it = it->next)
        if (s < it->end && it->start < e) return 0;  /* overlap */
    return 1;
}
static void interval_add(Interval **list, uint64_t s, uint64_t e)
{
    Interval *n = (Interval *)malloc(sizeof(Interval));
    n->start = s; n->end = e; n->next = *list; *list = n;
}
/* drop reservations that have fully elapsed (end <= mclk) to bound memory */
static void interval_gc(Interval **list)
{
    Interval **pp = list;
    while (*pp) {
        if ((*pp)->end <= mclk) { Interval *d = *pp; *pp = d->next; free(d); }
        else pp = &(*pp)->next;
    }
}

/* ================= Memory controller request queue ====================== */

typedef enum { REQ_FREE = 0, REQ_QUEUED, REQ_INFLIGHT, REQ_DONE } req_state_t;

typedef struct {
    req_state_t state;
    uint32_t    addr;
    int         is_write;
    mem_src_t   src;
    uint64_t    arrive;      /* cycle the request entered the queue (FCFS)  */
    uint64_t    ready_cycle; /* cycle the data is available (fill to L2)     */
    int         mshr;        /* owning MSHR index                            */
} MemReq;

#define MAX_REQ 256
static MemReq reqs[MAX_REQ];

/* ================= MSHRs + L2 fill pipeline ============================= */
/*
 * A public "handle" returned to the pipeline maps 1:1 to an MSHR entry. The
 * lifecycle of an L1 miss:
 *   1. memsys_request(): probe L2.
 *        - L2 hit  -> schedule a fill L2_HIT_LATENCY cycles from now.
 *        - L2 miss -> allocate MSHR, after L2_TO_MC_LATENCY enqueue a DRAM
 *                     request; when DRAM completes, after MC_TO_L2_LATENCY the
 *                     block is inserted into L2 and the fill is delivered.
 *   2. memsys_tick(): advance timers; when a request's fill_cycle is reached,
 *      insert into L2 (on miss path) and mark the handle done.
 *   3. memsys_done(): the stalling L1 stage polls; returns 1 on the fill cycle.
 */

typedef enum { MS_FREE = 0, MS_L2HIT_WAIT, MS_TO_MC, MS_DRAM, MS_TO_L2, MS_DONE } ms_state_t;

typedef struct {
    ms_state_t state;
    uint32_t   addr;
    int        is_write;
    mem_src_t  src;
    uint64_t   event_cycle; /* next state-transition cycle */
    int        req;         /* index into reqs[] while in DRAM, else -1 */
} Mshr;

static Mshr mshr[L2_NUM_MSHR];

static Cache *l2;

/* stats */
static uint64_t l2_accesses, l2_hits, l2_misses;
static uint64_t dram_reads, dram_row_hits, dram_row_conflicts, dram_row_misses;

/* ---- lifecycle --------------------------------------------------------- */

void memsys_init(void)
{
    mclk = 0;
    l2 = cache_new(L2_SIZE, L2_BLOCK, L2_ASSOC, REPL_LRU, INS_MRU, 32);
    memset(mshr, 0, sizeof(mshr));
    memset(reqs, 0, sizeof(reqs));
    cmdbus_res = databus_res = NULL;
    for (int b = 0; b < DRAM_BANKS; b++) { bank_res[b] = NULL; bank_open_row[b] = -1; }
    l2_accesses = l2_hits = l2_misses = 0;
    dram_reads = dram_row_hits = dram_row_conflicts = dram_row_misses = 0;
}

static void free_list(Interval *l) { while (l) { Interval *n = l->next; free(l); l = n; } }

void memsys_free(void)
{
    cache_free(l2); l2 = NULL;
    free_list(cmdbus_res); free_list(databus_res);
    for (int b = 0; b < DRAM_BANKS; b++) free_list(bank_res[b]);
    cmdbus_res = databus_res = NULL;
}

/* ---- request allocation ------------------------------------------------ */

static int alloc_req(void)
{
    for (int i = 0; i < MAX_REQ; i++)
        if (reqs[i].state == REQ_FREE) return i;
    return -1;
}

/* Try to schedule a DRAM request that is currently REQ_QUEUED. Returns the
 * data-ready cycle if schedulable at `mclk`, or 0 if not schedulable now.
 * If `commit` is set, the resource reservations and row-buffer state are
 * actually applied. */
static uint64_t try_schedule(MemReq *r, int commit)
{
    int bank = bank_of(r->addr);
    long row  = (long)row_of(r->addr);

    /* Determine the command sequence from row-buffer status. */
    int need_pre, need_act;
    if (bank_open_row[bank] == row)      { need_pre = 0; need_act = 0; } /* hit */
    else if (bank_open_row[bank] == -1)  { need_pre = 0; need_act = 1; } /* miss */
    else                                 { need_pre = 1; need_act = 1; } /* conflict */

    /* Lay commands back-to-back. Each command: 4 cycles on cmd/addr bus and
     * makes the bank busy for 100 cycles. The final RD occupies cmd bus for 4
     * cycles, and 100 cycles after it the data bus is used for 50 cycles. */
    uint64_t t = mclk;
    uint64_t cmd_slots[3]; int ncmd = 0;

    if (need_pre) cmd_slots[ncmd++] = 0; /* placeholder; filled below */
    if (need_act) cmd_slots[ncmd++] = 0;
    cmd_slots[ncmd++] = 0; /* RD/WR */

    /* Assign each command a start time: the previous command's bank-busy window
     * must clear (100 cycles) before the next command for the same bank. */
    uint64_t starts[3];
    uint64_t cur = t;
    for (int i = 0; i < ncmd; i++) {
        starts[i] = cur;
        cur = cur + DRAM_BANK_BUSY; /* next command to same bank after 100 cyc */
    }
    uint64_t rd_start   = starts[ncmd - 1];
    uint64_t data_start = rd_start + DRAM_BANK_BUSY;      /* data ready 100 later */
    uint64_t data_end   = data_start + DRAM_DATA_CYCLES;  /* 50-cycle transfer    */

    /* Check resource availability:
     *  - cmd/addr bus free for 4 cycles at each command start
     *  - bank free for 100 cycles at each command start
     *  - data bus free for 50 cycles at data_start                            */
    for (int i = 0; i < ncmd; i++) {
        if (!interval_free(cmdbus_res, starts[i], starts[i] + DRAM_BUS_CYCLES)) return 0;
        if (!interval_free(bank_res[bank], starts[i], starts[i] + DRAM_BANK_BUSY)) return 0;
    }
    if (!interval_free(databus_res, data_start, data_end)) return 0;

    if (commit) {
        for (int i = 0; i < ncmd; i++) {
            interval_add(&cmdbus_res, starts[i], starts[i] + DRAM_BUS_CYCLES);
            interval_add(&bank_res[bank], starts[i], starts[i] + DRAM_BANK_BUSY);
        }
        interval_add(&databus_res, data_start, data_end);
        /* open-row policy: the accessed row stays open */
        if (bank_open_row[bank] == row)          dram_row_hits++;
        else if (bank_open_row[bank] == -1)      dram_row_misses++;
        else                                     dram_row_conflicts++;
        bank_open_row[bank] = row;
        dram_reads++;
    }
    return data_end;  /* data available (and thus fill can begin) at data_end */
}

/* FR-FCFS: among REQ_QUEUED requests, pick a schedulable one preferring
 * (1) row-buffer hits, (2) earlier arrival, (3) memory-stage source. */
static int pick_request(void)
{
    int best = -1;
    int best_hit = 0; uint64_t best_arrive = 0; int best_src = 0;
    for (int i = 0; i < MAX_REQ; i++) {
        if (reqs[i].state != REQ_QUEUED) continue;
        if (try_schedule(&reqs[i], /*commit=*/0) == 0) continue; /* not schedulable now */
        int bank = bank_of(reqs[i].addr);
        int hit  = (bank_open_row[bank] == (long)row_of(reqs[i].addr));
        int better = 0;
        if (best == -1) better = 1;
        else if (hit != best_hit) better = hit;                       /* prefer hits */
        else if (reqs[i].arrive != best_arrive) better = reqs[i].arrive < best_arrive; /* older first */
        else better = reqs[i].src > best_src;                          /* MEM over FETCH */
        if (better) { best = i; best_hit = hit; best_arrive = reqs[i].arrive; best_src = reqs[i].src; }
    }
    return best;
}

/* ---- per-cycle advance -------------------------------------------------- */

void memsys_tick(void)
{
    mclk++;

    /* 1. Advance MSHR state machines. */
    for (int m = 0; m < L2_NUM_MSHR; m++) {
        Mshr *ms = &mshr[m];
        switch (ms->state) {
        case MS_L2HIT_WAIT:
            if (mclk >= ms->event_cycle) {
                /* L2 hit: promote block (already present), deliver fill. */
                ms->state = MS_DONE;
            }
            break;
        case MS_TO_MC:
            if (mclk >= ms->event_cycle) {
                /* enqueue DRAM request */
                int ri = alloc_req();
                assert(ri >= 0);
                reqs[ri].state = REQ_QUEUED;
                reqs[ri].addr = ms->addr;
                reqs[ri].is_write = ms->is_write;
                reqs[ri].src = ms->src;
                reqs[ri].arrive = mclk;
                reqs[ri].mshr = m;
                ms->req = ri;
                ms->state = MS_DRAM;
            }
            break;
        case MS_DRAM:
            /* handled when the request's DRAM access completes (below) */
            break;
        case MS_TO_L2:
            if (mclk >= ms->event_cycle) {
                /* insert block into L2 and deliver fill to L1 */
                cache_fill(l2, ms->addr, ms->is_write);
                ms->state = MS_DONE;
            }
            break;
        default: break;
        }
    }

    /* 2. Memory controller: schedule at most one request this cycle. */
    int ri = pick_request();
    if (ri >= 0) {
        uint64_t ready = try_schedule(&reqs[ri], /*commit=*/1);
        reqs[ri].state = REQ_INFLIGHT;
        reqs[ri].ready_cycle = ready;
    }

    /* 3. Complete in-flight DRAM requests whose data is ready. */
    for (int i = 0; i < MAX_REQ; i++) {
        if (reqs[i].state != REQ_INFLIGHT) continue;
        if (mclk >= reqs[i].ready_cycle) {
            int m = reqs[i].mshr;
            /* after MC_TO_L2_LATENCY the block is inserted into L2 + filled */
            mshr[m].state = MS_TO_L2;
            mshr[m].event_cycle = mclk + MC_TO_L2_LATENCY;
            mshr[m].req = -1;
            reqs[i].state = REQ_FREE;
        }
    }

    /* 4. GC elapsed reservations occasionally. */
    if ((mclk & 0x3F) == 0) {
        interval_gc(&cmdbus_res);
        interval_gc(&databus_res);
        for (int b = 0; b < DRAM_BANKS; b++) interval_gc(&bank_res[b]);
    }
}

/* ---- L1 interface ------------------------------------------------------- */

mem_handle_t memsys_request(uint32_t addr, int is_write, mem_src_t src)
{
    /* find a free MSHR */
    int m = -1;
    for (int i = 0; i < L2_NUM_MSHR; i++)
        if (mshr[i].state == MS_FREE) { m = i; break; }
    if (m < 0) return -1;  /* no MSHR (won't happen for in-order pipeline) */

    mshr[m].addr = addr;
    mshr[m].is_write = is_write;
    mshr[m].src = src;
    mshr[m].req = -1;

    /* probe the L2 immediately (same cycle as the L1 miss) */
    l2_accesses++;
    if (cache_probe(l2, addr)) {
        l2_hits++;
        if (is_write) { /* mark dirty on hit path */
            /* cache_probe already promoted; set dirty via a write access */
            cache_access(l2, addr, 1);
            l2_accesses--; l2_hits--; /* undo double-count from cache_access */
        }
        mshr[m].state = MS_L2HIT_WAIT;
        mshr[m].event_cycle = mclk + L2_HIT_LATENCY;
    } else {
        l2_misses++;
        mshr[m].state = MS_TO_MC;
        mshr[m].event_cycle = mclk + L2_TO_MC_LATENCY;
    }
    return m;
}

int memsys_done(mem_handle_t h)
{
    if (h < 0 || h >= L2_NUM_MSHR) return 1;
    if (mshr[h].state == MS_DONE) {
        mshr[h].state = MS_FREE;   /* free the MSHR/handle */
        return 1;
    }
    return 0;
}

void memsys_print_stats(void)
{
    if (getenv("CA_QUIET_CACHE")) return;
    double l2hr = l2_accesses ? 100.0 * l2_hits / l2_accesses : 0.0;
    fprintf(stderr,
        "  L2-cache: %llu accesses, %llu hits, %llu misses, hit-rate %.2f%%\n"
        "  DRAM: %llu reads, row-hits %llu, row-misses %llu, row-conflicts %llu\n",
        (unsigned long long)l2_accesses, (unsigned long long)l2_hits,
        (unsigned long long)l2_misses, l2hr,
        (unsigned long long)dram_reads, (unsigned long long)dram_row_hits,
        (unsigned long long)dram_row_misses, (unsigned long long)dram_row_conflicts);
}
