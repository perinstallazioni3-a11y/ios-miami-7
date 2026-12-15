// veux-arcturus-cp: the first stages of Arcturus's probe (HakiOS, graphics/arcturus/tools/probe.cpp, stages 1-4 and
// 5a/5b; MIT, Copyright (c) 2025-2026 the HakiOS authors) on veux's Adreno 619 through the kernel's HakiosGPU
// service, with Arcturus's tables changed for the 619 (a619.patch): a copy of half a megabyte, fills, forty command
// buffers in flight, the copy speed; then, only if all of those passed, the two smallest compute kernels (end_only:
// one `end`; fill_id: out[gid] = gid * K + c), whose code is plain a6xx, the 619's too. One line per check
// ("veux-arcturus: ok ..." or "FAIL ..."), the exit status is the number of failures.
#include <chrono>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

#include "arcturus-engine/command.hpp"
#include "validation/fixtures/end_only.hpp"
#include "validation/fixtures/fill_id.hpp"

using namespace arcturus::engine;

static int failures = 0;

static void report(bool ok, const std::string& what) {
    std::printf("veux-arcturus: %s %s\n", ok ? "ok  " : "FAIL", what.c_str());
    std::fflush(stdout);
    failures += !ok;
}

int main(int argc, char** argv) {
    setvbuf(stdout, nullptr, _IONBF, 0);
    // (started at boot with veuxgputest: that one goes first, alone with the GPU; by hand, through veuxsh, "now")
    if (argc < 2 || std::string(argv[1]) != "now") std::this_thread::sleep_for(std::chrono::seconds(60));
    std::printf("veux-arcturus: started\n");
    std::string why;
    auto transport = openKernelGpu(&why);
    if (transport == nullptr) {
        std::printf("veux-arcturus: no GPU: %s\n", why.c_str());
        return 100;
    }
    Gpu gpu(std::move(transport));
    uint64_t id = 0, chip = 0, gmem = 0;
    // the kernel answers only once its own GPU tests have passed (kIOReturnNotReady before: EIO here), a few minutes
    // after boot at most: asked every 10 s for 10 minutes
    int e = 0;
    for (int t = 0; t < 60 && (e = gpu.param(kParamGpuId, &id)) != 0; t++) {
        std::this_thread::sleep_for(std::chrono::seconds(10));
    }
    if (e != 0) {
        std::printf("veux-arcturus: the GPU never became ready (%d)\n", e);
        return 100;
    }
    gpu.param(kParamChipId, &chip);
    gpu.param(kParamGmemSize, &gmem);
    std::printf("veux-arcturus: GPU %llu, chip id 0x%llx, GMEM %llu KiB\n", (unsigned long long)id,
                (unsigned long long)chip, (unsigned long long)(gmem / 1024));
    auto queue = CommandQueue::make(gpu, &why);
    if (queue == nullptr) {
        report(false, "a queue: " + why);
        return 1;
    }

    // 1. a copy, checked byte for byte and around its edges
    const uint64_t mb = 1 << 20;
    auto a = newBuffer(gpu, mb, &why), b = newBuffer(gpu, mb, &why);
    if (a == nullptr || b == nullptr) {
        report(false, "two buffers of a megabyte: " + why);
        return 1;
    }
    std::vector<uint32_t> pattern(mb / 4);
    std::mt19937 rng(1);
    for (auto& w : pattern) w = rng();
    memcpy(a->contents(), pattern.data(), mb);
    memset(b->contents(), 0, mb);
    // "now fill": the dispatches alone (for counting what one dispatch does on the GPU's counters)
    const bool fillOnly = argc > 2 && std::string(argv[2]) == "fill";
    if (!fillOnly) {
    {
        auto cb = queue->commandBuffer();
        bool recorded = cb->copy(*a, 4096, *b, 8192, 500000);
        cb->commit();
        cb->waitUntilCompleted();
        std::vector<uint8_t> back(mb);
        memcpy(back.data(), b->contents(), mb);
        bool same = memcmp(back.data() + 8192, reinterpret_cast<uint8_t*>(pattern.data()) + 4096, 500000) == 0;
        bool edges = true;
        for (size_t i = 0; i < 8192; i++) edges = edges && back[i] == 0;
        for (size_t i = 8192 + 500000; i < mb; i++) edges = edges && back[i] == 0;
        report(recorded && cb->status() == CommandBuffer::kCompleted && same && edges,
               "CP_MEMCPY of 500000 bytes: " + std::string(same ? "the bytes are the same" : "the bytes DIFFER") +
                   (edges ? ", nothing around them touched" : ", bytes around them CHANGED") +
                   (cb->error().empty() ? "" : " (" + cb->error() + ")"));
        if (cb->status() != CommandBuffer::kCompleted) {
            std::printf("veux-arcturus: %d failed (stopped: the first submission did not complete)\n", failures);
            return failures;
        }
    }

    // 2. fills of awkward lengths at an offset
    for (uint64_t len : {4ull, 256ull, 260ull, 65540ull, 999996ull}) {
        memset(b->contents(), 0x11, mb);
        auto cb = queue->commandBuffer();
        cb->fill(*b, 16, len, 0xa5);
        cb->commit();
        cb->waitUntilCompleted();
        std::vector<uint8_t> back(mb);
        memcpy(back.data(), b->contents(), mb);
        bool ok = back[15] == 0x11 && (16 + len >= mb || back[16 + len] == 0x11);
        for (uint64_t i = 16; i < 16 + len; i++) ok = ok && back[i] == 0xa5;
        report(ok && cb->status() == CommandBuffer::kCompleted, "fill of " + std::to_string(len) + " bytes at 16");
    }

    // 3. forty command buffers in flight: handlers in commit order, memory as the last left it
    {
        std::vector<int> order;
        std::mutex m;
        std::vector<std::shared_ptr<CommandBuffer>> all;
        for (int i = 0; i < 40; i++) {
            auto cb = queue->commandBuffer();
            cb->fill(*b, 4 * uint64_t(i), 4, uint8_t(i + 1));
            cb->addCompletedHandler([&, i](CommandBuffer&) {
                std::lock_guard<std::mutex> g(m);
                order.push_back(i);
            });
            cb->commit();
            all.push_back(cb);
        }
        for (auto& cb : all) cb->waitUntilCompleted();
        bool inOrder = order.size() == 40;
        for (int i = 0; inOrder && i < 40; i++) inOrder = order[i] == i;
        std::vector<uint8_t> back(160);
        memcpy(back.data(), b->contents(), 160);
        bool mem = true;
        for (int i = 0; i < 40; i++) mem = mem && back[4 * i] == i + 1;
        report(inOrder && mem, "40 command buffers in flight: handlers " + std::string(inOrder ? "in order" : "OUT OF ORDER") +
                                   ", memory " + (mem ? "as written" : "WRONG"));
    }

    // 4. the copy speed: 16 MB, five times
    {
        auto big1 = newBuffer(gpu, 16 * mb, &why), big2 = newBuffer(gpu, 16 * mb, &why);
        if (big1 && big2) {
            int64_t best = 0;
            bool ok = true;
            for (int i = 0; i < 5 && ok; i++) {
                auto cb = queue->commandBuffer();
                cb->copy(*big1, 0, *big2, 0, 16 * mb);
                cb->commit();
                cb->waitUntilCompleted();
                ok = cb->status() == CommandBuffer::kCompleted;
                why = cb->error();
                if (ok && (best == 0 || cb->gpuNanoseconds() < best)) best = cb->gpuNanoseconds();
            }
            report(ok && best > 0, ok && best > 0 ? "16 MB by CP_MEMCPY in " + std::to_string(best / 1000) + " us at best (" +
                                                        std::to_string(int(16.0 * mb / best * 1000)) + " MB/s)"
                                                  : "16 MB by CP_MEMCPY: " + why);
        } else {
            report(false, "two buffers of 16 MB: " + why);
        }
    }
    }
    // 5. compute, only on a command processor that did all of the above
    if (failures != 0) {
        std::printf("veux-arcturus: %d failed (no shader tried)\n", failures);
        return failures;
    }
    {
        const uint32_t words = 1024, c = 0x00001234, canary = 0xa5a5a5a5u;
        auto out = newBuffer(gpu, 4 * words, &why);
        if (out == nullptr) {
            report(false, "a buffer for the dispatches: " + why);
            return failures;
        }
        compute::Options chosen;
        auto prefill = [&] {
            auto* w = static_cast<uint32_t*>(out->contents());
            for (uint32_t i = 0; i < words; i++) w[i] = canary;
        };
        auto count = [&](uint32_t want_c, uint32_t* right, uint32_t* untouched) {
            std::vector<uint32_t> back(words);
            memcpy(back.data(), out->contents(), 4 * words);
            *right = *untouched = 0;
            for (uint32_t g = 0; g < words; g++) {
                *right += back[g] == g * 0x9E3779B1u + want_c;
                *untouched += back[g] == canary;
            }
        };
        // 5a. one `end`: the fence must pass and nothing may be written
        prefill();
        {
            const uint32_t g[3] = {1, 1, 1};
            auto cb = queue->commandBuffer();
            cb->dispatch(kernels::end_only, g, nullptr, std::vector<Binding>{}, nullptr, chosen);
            cb->commit();
            cb->waitUntilCompleted();
            uint32_t right, untouched;
            count(c, &right, &untouched);
            report(cb->status() == CommandBuffer::kCompleted && untouched == words,
                   "dispatch of end_only: " + std::string(cb->status() == CommandBuffer::kCompleted ? "completed" : "did NOT complete") +
                       ", " + std::to_string(untouched) + " of " + std::to_string(words) + " words untouched" +
                       (cb->error().empty() ? "" : " (" + cb->error() + ")"));
            if (cb->status() != CommandBuffer::kCompleted) {
                std::printf("veux-arcturus: %d failed (stopped after end_only)\n", failures);
                return failures;
            }
        }
        // 5b. fill_id over 16 groups of 64: every word says which invocation wrote it
        prefill();
        {
            const uint32_t g[3] = {16, 1, 1};
            uint32_t imm[4] = {c, 0, 0, 0};
            auto cb = queue->commandBuffer();
            cb->dispatch(kernels::fill_id, g, nullptr, std::vector<Binding>{Binding{out.get(), 0}}, imm, chosen);
            cb->commit();
            cb->waitUntilCompleted();
            uint32_t right, untouched;
            count(c, &right, &untouched);
            report(cb->status() == CommandBuffer::kCompleted && right == words,
                   "dispatch of fill_id, 16 groups of 64: " + std::to_string(right) + " of " + std::to_string(words) +
                       " words right, " + std::to_string(untouched) + " untouched" +
                       (cb->error().empty() ? "" : " (" + cb->error() + ")"));
        }
    }
    std::printf("veux-arcturus: %d failed\n", failures);
    return failures;
}
