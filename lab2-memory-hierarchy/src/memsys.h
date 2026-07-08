/*
 * Computer Architecture - Prof. Onur Mutlu, ETH Zurich (Fall 2022)
 * Lab 2: Memory Hierarchy (unified L2 cache + DRAM main memory)
 *
 * This module replaces Lab 1's constant 50-cycle L1 miss latency with a
 * variable latency produced by a unified L2 cache backed by a cycle-accurate
 * DRAM model with an FR-FCFS memory controller.
 *
 * Interface used by the pipeline (pipe.c):
 *   - memsys_init()/memsys_free(): lifecycle
 *   - memsys_tick(): advance the memory system by one cycle (call once/cycle)
 *   - memsys_request(): issue an L1 miss into the hierarchy; returns a handle
 *   - memsys_done(): poll whether a previously issued request has been filled
 *
 * Our own implementation (not part of the course skeleton).
 */

#ifndef _MEMSYS_H_
#define _MEMSYS_H_

#include <stdint.h>
#include "cache.h"

/* ---- Timing parameters (from the Lab 2 handout) ------------------------- */
#define L2_HIT_LATENCY      15   /* L2 hit -> fill notification after 15 cycles */
#define L2_TO_MC_LATENCY     5   /* L2 -> memory controller latency            */
#define MC_TO_L2_LATENCY     5   /* memory controller -> L2 fill latency       */

#define DRAM_BANKS           8
#define DRAM_BUS_CYCLES      4   /* a command occupies cmd/addr bus for 4 cyc  */
#define DRAM_BANK_BUSY     100   /* bank busy for 100 cycles after a command   */
#define DRAM_DATA_CYCLES    50   /* data transfer occupies the data bus 50 cyc */

/* L2 geometry: 256 KB, 16-way, 32 B blocks -> 512 sets, index addr[13:5]. */
#define L2_SIZE       (256 * 1024)
#define L2_ASSOC      16
#define L2_BLOCK      32
#define L2_NUM_MSHR   16

/* Opaque request handle. -1 means "no request". */
typedef int mem_handle_t;

/* Source of an L1 miss: fetch (I-cache) or memory (D-cache) stage. The handout
 * uses this to break scheduling ties (memory-stage requests are prioritized). */
typedef enum { MEM_SRC_FETCH = 0, MEM_SRC_MEM = 1 } mem_src_t;

void         memsys_init(void);
void         memsys_free(void);

/* Advance the memory system by exactly one cycle. Must be called once per
 * processor cycle (from pipe_cycle), after the pipeline stages run. */
void         memsys_tick(void);

/* Issue a request for the block containing `addr` into the hierarchy. `is_write`
 * marks a store (for L2 dirty bookkeeping). Returns a handle to poll, or -1 if
 * no MSHR is available (should not happen in this in-order pipeline). */
mem_handle_t memsys_request(uint32_t addr, int is_write, mem_src_t src);

/* Returns 1 once the block for `h` has been filled and the requesting L1 may
 * insert it and unstall on the next cycle. Frees the handle when it returns 1. */
int          memsys_done(mem_handle_t h);

/* Statistics accessors (printed on halt). */
void         memsys_print_stats(void);

#endif /* _MEMSYS_H_ */
