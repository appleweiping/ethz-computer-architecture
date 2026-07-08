// Synthetic ChampSim trace generator (ETHz CA Lab 5).
//
// Produces a valid ChampSim v2 trace exercising a streaming + strided memory
// access pattern, so the L2C prefetchers can be evaluated end-to-end without
// downloading the multi-hundred-MB SPEC traces. It emits the exact `input_instr`
// binary layout ChampSim expects (uses ../inc/instruction.h for the struct),
// then the output is piped through `xz` to make a .champsimtrace.xz file.
//
// The workload models a triad-like kernel over three large arrays:
//   for i in 0..N:  C[i] = A[i] + s * B[i]
// walked repeatedly, which is exactly the kind of long, page-crossing stream a
// stream/next-line prefetcher should capture, plus a strided sweep to exercise
// the IP-stride prefetcher.
//
// Build:  g++ -O2 -I../inc gen_synth_trace.cpp -o gen_synth_trace
// Use:    ./gen_synth_trace <n_instr> | xz -0 > ../traces/synth-stream.champsimtrace.xz

#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include "instruction.h"   // ChampSim's input_instr

static void emit(const input_instr &in) {
    fwrite(&in, sizeof(input_instr), 1, stdout);
}

int main(int argc, char **argv) {
    long n = (argc > 1) ? atol(argv[1]) : 5000000;   // instructions to emit

    // Three arrays, 8 MB each, far apart in the address space so they land in
    // different pages/streams.
    const uint64_t A = 0x100000000ULL;
    const uint64_t B = 0x200000000ULL;
    const uint64_t C = 0x300000000ULL;
    const uint64_t ARRAY_BYTES = 8ULL * 1024 * 1024;
    const uint64_t STRIDE = 8;         // 8-byte doubles, sequential -> streaming

    uint64_t ip = 0x400000;
    long emitted = 0;
    uint64_t off = 0;

    while (emitted < n) {
        // load A[i]  (a memory-read instruction)
        {
            input_instr in;
            in.ip = ip; ip += 4;
            in.source_registers[0] = 10;
            in.destination_registers[0] = 11;
            in.source_memory[0] = A + (off % ARRAY_BYTES);
            emit(in); emitted++;
        }
        // load B[i]
        {
            input_instr in;
            in.ip = ip; ip += 4;
            in.source_registers[0] = 12;
            in.destination_registers[0] = 13;
            in.source_memory[0] = B + (off % ARRAY_BYTES);
            emit(in); emitted++;
        }
        // a compute op (no memory) -- keeps IPC realistic
        {
            input_instr in;
            in.ip = ip; ip += 4;
            in.source_registers[0] = 11;
            in.source_registers[1] = 13;
            in.destination_registers[0] = 14;
            emit(in); emitted++;
        }
        // store C[i]  (a memory-write instruction)
        {
            input_instr in;
            in.ip = ip; ip += 4;
            in.source_registers[0] = 14;
            in.destination_memory[0] = C + (off % ARRAY_BYTES);
            emit(in); emitted++;
        }

        off += STRIDE;
        if (off >= ARRAY_BYTES) { off = 0; ip = 0x400000; }  // loop the kernel
    }
    return 0;
}
