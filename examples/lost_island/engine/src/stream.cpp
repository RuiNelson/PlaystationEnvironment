#include "engine/stream.hpp"

#include "hw/gpu.hpp"

namespace stream {

namespace {

constexpr u32 kMost = 48;

struct Job {
    u32   sector, sectors;
    void *to;
    Done  done;
    u32   what;
    Haste haste;
    bool  taken; ///< by the drive
};
struct State {
    Job     jobs[kMost];
    u32     count;
    u32     running[disc::kParts]; ///< jobs that are read now, in the disc's order
    u32     run, told;             ///< how many, and of how many it is known already
    u32     head;                  ///< the sector after the last one that was read
    Figures figures;
} state;

/// Whether everything that was to be read now is there. Tells of each thing once.
bool collect() {
    const bool over = !disc::busy();
    const u32  there = over ? state.run : least(disc::arrived(), state.run);
    for (; state.told < there; ++state.told) {
        const Job job = state.jobs[state.running[state.told]];
        state.jobs[state.running[state.told]].done = nullptr; // its place is free once the others are done too
        job.done(job.what);
    }
    if (!over || state.run == 0)
        return over;
    u32 kept = 0;
    for (u32 i = 0; i < state.count; ++i)
        if (state.jobs[i].done)
            state.jobs[kept++] = state.jobs[i];
    state.count = kept;
    state.run = state.told = 0;
    return true;
}

} // namespace

void start() { state = {}; }

bool read(const disc::File &file, u32 from, u32 sectors, void *to, Haste haste, Done done, u32 what) {
    if (state.count == kMost)
        return false;
    state.jobs[state.count++] = {file.sector + from, sectors, to, done, what, haste, false};
    return true;
}

void hasten(Done done, u32 what, Haste haste) {
    for (u32 i = 0; i < state.count; ++i)
        if (state.jobs[i].done == done && state.jobs[i].what == what && state.jobs[i].haste < haste)
            state.jobs[i].haste = haste;
}

void step() {
    if (!collect() || state.count == 0)
        return;
    const auto better = [](const Job &a, const Job &b) {
        if (a.haste != b.haste)
            return a.haste > b.haste;
        return a.sector - state.head < b.sector - state.head; // behind the head counts as very far
    };
    u32 best = 0;
    for (u32 i = 1; i < state.count; ++i)
        if (better(state.jobs[i], state.jobs[best]))
            best = i;
    disc::Part parts[disc::kParts];
    const u32  first = state.jobs[best].sector;
    u32        next  = first;
    for (u32 i = best; i < state.count && state.run < disc::kParts;) {
        Job &job                    = state.jobs[i];
        parts[state.run]            = {job.to, job.sectors};
        state.running[state.run++]  = i;
        job.taken                   = true;
        next += job.sectors;
        // Whoever comes right after it on the disc comes along.
        for (i = 0; i < state.count && (state.jobs[i].taken || state.jobs[i].sector != next); ++i) {
        }
    }
    disc::begin(first, parts, state.run);
    state.figures.sectors += next - first;
    state.figures.places += first != state.head ? 1 : 0;
    state.head = next;
}

void wait(bool (*so)()) {
    if (so())
        return;
    const u32 before = gpu::field(), late = gpu::late();
    ++state.figures.waits;
    for (step(); !so(); step())
        hw::sleep();
    state.figures.waited += gpu::field() - before;
    state.figures.late += gpu::late() - late;
}

bool           idle() { return state.count == 0; }
const Figures &figures() { return state.figures; }

} // namespace stream
