/*
 * Computer Architecture - Prof. Onur Mutlu, ETH Zurich (Fall 2022)
 * Lab 1: Simulating and Exploring Cache Behavior
 *
 * Generic set-associative cache model with configurable geometry and
 * pluggable replacement / insertion policies. The same structure is used
 * for both the L1 instruction cache and the L1 data cache (and, in Lab 2,
 * for the unified L2 cache).
 *
 * This is our own implementation (not part of the course skeleton).
 */

#ifndef _CACHE_H_
#define _CACHE_H_

#include <stdint.h>

/* Replacement policy: which block in a set is evicted on a miss. */
typedef enum {
    REPL_LRU = 0,   /* evict least-recently-used block (baseline) */
    REPL_MRU,       /* evict most-recently-used block */
    REPL_RANDOM,    /* evict a pseudo-random block */
    REPL_FIFO       /* evict the oldest-inserted block */
} repl_policy_t;

/* Insertion policy: where in the recency stack a freshly filled block lands.
 * MRU is the baseline (LIP inserts at the LRU position; BIP is a probabilistic
 * mix -- see Qureshi et al., "Adaptive Insertion Policies", ISCA 2007). */
typedef enum {
    INS_MRU = 0,    /* insert at most-recently-used position (baseline) */
    INS_LIP,        /* LRU Insertion Policy: insert at LRU position */
    INS_BIP         /* Bimodal Insertion Policy: mostly LIP, occasionally MRU */
} ins_policy_t;

/* One cache line / block. */
typedef struct {
    int      valid;
    uint32_t tag;
    int      dirty;      /* modelled for the data cache; instantaneous WB */
    uint64_t lru;        /* recency stamp -- larger == more recently used */
    uint64_t fifo;       /* insertion stamp for FIFO replacement */
} CacheLine;

typedef struct {
    /* geometry */
    int      block_size;   /* bytes per block */
    int      num_sets;
    int      assoc;        /* ways per set */
    int      block_bits;   /* log2(block_size) */
    int      set_bits;     /* log2(num_sets) */

    /* policies */
    repl_policy_t repl;
    ins_policy_t  ins;
    int      bip_epsilon;  /* 1/epsilon fraction of BIP fills go to MRU */

    /* storage: num_sets * assoc lines, row-major by set */
    CacheLine *lines;

    /* bookkeeping */
    uint64_t clock;        /* monotonically increasing recency counter */
    uint32_t rng;          /* xorshift state for random replacement */

    /* statistics */
    uint64_t accesses;
    uint64_t hits;
    uint64_t misses;
    uint64_t evictions;
    uint64_t dirty_evictions;
} Cache;

/* Create a cache. size_bytes = block_size * num_sets * assoc.
 * repl/ins select policies; bip_epsilon is only used for INS_BIP (typical 32). */
Cache *cache_new(int size_bytes, int block_size, int assoc,
                 repl_policy_t repl, ins_policy_t ins, int bip_epsilon);

void   cache_free(Cache *c);

/* Probe the cache for the block containing `addr`.
 * Returns 1 on hit, 0 on miss. On a hit the block's recency is updated
 * according to the insertion policy semantics for promotion (always MRU). */
int    cache_probe(Cache *c, uint32_t addr);

/* Insert the block containing `addr` (call this on a miss once the block has
 * been fetched from the lower level). Handles allocation into an invalid way
 * or replacement of a victim per the configured policies. If is_write is set,
 * the newly inserted block is marked dirty. */
void   cache_fill(Cache *c, uint32_t addr, int is_write);

/* Combined access used by the pipeline: probe, and on a hit optionally mark
 * dirty (for stores). Returns 1 on hit, 0 on miss. Does NOT fill on miss --
 * the caller fills after modelling the miss latency (so recency/timing line
 * up with the cycle the block is actually inserted). */
int    cache_access(Cache *c, uint32_t addr, int is_write);

#endif /* _CACHE_H_ */
