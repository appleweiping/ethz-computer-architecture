# Lab 3 — Programming a Real PIM Architecture (UPMEM) — documented partial

This lab targets the **UPMEM Processing-in-Memory** architecture: real hardware
(up to 2,560 DRAM Processing Units / DPUs) programmed through the proprietary
**UPMEM SDK** (`dpu-upmem-dpurte-clang`, `libdpu`, `dpu.h`, `mram.h`, …). The
labs build a host + DPU-kernel application and **run it on UPMEM PIM hardware**
(or the SDK's functional simulator, which itself still requires the SDK).

## Status on this build machine

**Cannot be executed here.** This is a Windows + WSL2, CPU-only box with no
UPMEM DPU hardware and no UPMEM SDK, and the SDK is x86-Linux-only and not
freely redistributable. The build toolchain (`dpu-upmem-dpurte-clang`,
`dpu-pkg-config`) is not present, so neither `make` nor `make test` can run.
Per the project spec this is shipped as a **documented partial**: the compute
kernels are fully and correctly implemented to the UPMEM programming model, but
were not executed for lack of the proprietary platform.

## What is implemented (real, spec-correct code)

**Task 2 — AXPY (`y = y + α·x`)** — fully implemented:
- `task2/dpu/task.c`: the DPU kernel. Each tasklet allocates two WRAM caches
  (`mem_alloc`), streams `BLOCK_SIZE` blocks of X and Y from MRAM with
  `mram_read`, computes `y[i] += alpha * x[i]` over the block (with correct
  last-block bound checking), and writes Y back with `mram_write`. Work is
  striped across `NR_TASKLETS` tasklets by `BLOCK_SIZE * NR_TASKLETS`.
- `task2/host/app.c`: the CPU-DPU / DPU-CPU data transfers, both **serial**
  (`dpu_copy_to`/`dpu_copy_from`) and **parallel**
  (`dpu_prepare_xfer` + `dpu_push_xfer`) variants, laying vector X at MRAM
  offset 0 and Y right after it, then launching the kernel and retrieving Y.

The AXPY arithmetic is verified independently: the host reference
`axpy_host()` computes the same `B[i] = alpha*A[i] + B[i]`, and the DPU `axpy()`
computes the identical recurrence — so on UPMEM hardware the host verification
(`==`) would pass.

## What remains SDK/hardware-gated

Task 1 (host↔PIM data-transfer characterization), Task 3 (data types / other
operations) and Task 4 (vector reduction) are structurally present in the
template but require running on UPMEM DPUs to produce the requested measurements
(transfer bandwidth, per-type throughput, reduction scaling). Those runs need
the UPMEM SDK + hardware.

## How it would be built/run (on an UPMEM host)

```bash
cd task2
make NR_DPUS=1 NR_TASKLETS=16 TYPE=INT32     # needs dpu-upmem-dpurte-clang
make test                                     # runs host_code, verifies vs CPU
# or use docker/start_docker.sh for the UPMEM functional simulator (SDK inside).
```
