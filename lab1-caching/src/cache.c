/*
 * Computer Architecture - Prof. Onur Mutlu, ETH Zurich (Fall 2022)
 * Lab 1: Simulating and Exploring Cache Behavior
 *
 * Generic set-associative cache implementation. See cache.h for the API.
 * Our own implementation (not part of the course skeleton).
 */

#include "cache.h"
#include <stdlib.h>
#include <string.h>
#include <assert.h>

static int ilog2(int x)
{
    int r = 0;
    while (x > 1) { x >>= 1; r++; }
    return r;
}

Cache *cache_new(int size_bytes, int block_size, int assoc,
                 repl_policy_t repl, ins_policy_t ins, int bip_epsilon)
{
    assert(size_bytes  > 0);
    assert(block_size  > 0);
    assert(assoc       > 0);
    assert((size_bytes % (block_size * assoc)) == 0);

    Cache *c = (Cache *)calloc(1, sizeof(Cache));
    c->block_size = block_size;
    c->assoc      = assoc;
    c->num_sets   = size_bytes / (block_size * assoc);
    c->block_bits = ilog2(block_size);
    c->set_bits   = ilog2(c->num_sets);
    c->repl       = repl;
    c->ins        = ins;
    c->bip_epsilon = bip_epsilon > 0 ? bip_epsilon : 32;

    c->lines = (CacheLine *)calloc((size_t)c->num_sets * c->assoc, sizeof(CacheLine));
    c->clock = 1;
    c->rng   = 0xC0FFEEu;
    return c;
}

void cache_free(Cache *c)
{
    if (!c) return;
    free(c->lines);
    free(c);
}

static inline uint32_t xorshift32(Cache *c)
{
    uint32_t x = c->rng;
    x ^= x << 13; x ^= x >> 17; x ^= x << 5;
    c->rng = x;
    return x;
}

/* Address breakdown. The set index is taken from the bits immediately above
 * the block offset; per the handout, the instruction cache uses PC[10:5] and
 * the data cache uses addr[12:5], both of which correspond exactly to the
 * standard (addr >> block_bits) & (num_sets-1) breakdown for their geometries. */
static inline int   set_index(Cache *c, uint32_t addr) {
    return (addr >> c->block_bits) & (c->num_sets - 1);
}
static inline uint32_t tag_of(Cache *c, uint32_t addr) {
    return addr >> (c->block_bits + c->set_bits);
}
static inline CacheLine *set_base(Cache *c, int set) {
    return &c->lines[(size_t)set * c->assoc];
}

/* Promote a line to the most-recently-used position (used on every hit and,
 * for the baseline insertion policy, on fill). */
static inline void touch_mru(Cache *c, CacheLine *ln) {
    ln->lru = c->clock++;
}

int cache_probe(Cache *c, uint32_t addr)
{
    int set = set_index(c, addr);
    uint32_t tag = tag_of(c, addr);
    CacheLine *base = set_base(c, set);

    c->accesses++;
    for (int w = 0; w < c->assoc; w++) {
        if (base[w].valid && base[w].tag == tag) {
            c->hits++;
            touch_mru(c, &base[w]);   /* hits always promote to MRU */
            return 1;
        }
    }
    c->misses++;
    return 0;
}

/* Choose the victim way within a set according to the replacement policy.
 * Invalid ways are always preferred (they are "free"). */
static int pick_victim(Cache *c, CacheLine *base)
{
    /* prefer an invalid way */
    for (int w = 0; w < c->assoc; w++)
        if (!base[w].valid)
            return w;

    switch (c->repl) {
    case REPL_MRU: {
        int v = 0; uint64_t best = base[0].lru;
        for (int w = 1; w < c->assoc; w++)
            if (base[w].lru > best) { best = base[w].lru; v = w; }
        return v;
    }
    case REPL_RANDOM:
        return (int)(xorshift32(c) % (uint32_t)c->assoc);
    case REPL_FIFO: {
        int v = 0; uint64_t best = base[0].fifo;
        for (int w = 1; w < c->assoc; w++)
            if (base[w].fifo < best) { best = base[w].fifo; v = w; }
        return v;
    }
    case REPL_LRU:
    default: {
        int v = 0; uint64_t best = base[0].lru;
        for (int w = 1; w < c->assoc; w++)
            if (base[w].lru < best) { best = base[w].lru; v = w; }
        return v;
    }
    }
}

void cache_fill(Cache *c, uint32_t addr, int is_write)
{
    int set = set_index(c, addr);
    uint32_t tag = tag_of(c, addr);
    CacheLine *base = set_base(c, set);

    int v = pick_victim(c, base);
    CacheLine *ln = &base[v];

    if (ln->valid) {
        c->evictions++;
        if (ln->dirty) c->dirty_evictions++;   /* handled instantaneously */
    }

    ln->valid = 1;
    ln->tag   = tag;
    ln->dirty = is_write ? 1 : 0;
    ln->fifo  = c->clock;   /* insertion stamp for FIFO */

    /* Insertion policy controls the initial recency position. */
    switch (c->ins) {
    case INS_LIP:
        /* Insert at the LRU position: give it the oldest recency stamp so it
         * is the next victim unless it is re-referenced. */
        ln->lru = 0;
        c->clock++;
        break;
    case INS_BIP:
        /* Bimodal: usually LIP, but with probability 1/epsilon insert at MRU. */
        if ((xorshift32(c) % (uint32_t)c->bip_epsilon) == 0)
            touch_mru(c, ln);
        else { ln->lru = 0; c->clock++; }
        break;
    case INS_MRU:
    default:
        touch_mru(c, ln);
        break;
    }
}

int cache_access(Cache *c, uint32_t addr, int is_write)
{
    int set = set_index(c, addr);
    uint32_t tag = tag_of(c, addr);
    CacheLine *base = set_base(c, set);

    c->accesses++;
    for (int w = 0; w < c->assoc; w++) {
        if (base[w].valid && base[w].tag == tag) {
            c->hits++;
            touch_mru(c, &base[w]);
            if (is_write) base[w].dirty = 1;
            return 1;
        }
    }
    c->misses++;
    return 0;
}
