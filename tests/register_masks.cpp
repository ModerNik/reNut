#include "renut_engine/gpu/render/register_masks.h"

#include <cstdio>
#include <random>

using namespace renut::gpu;

static bool Check(const uint32_t (&used)[8]) {
    uint64_t groups = 0;
    uint32_t valid[8] = {};
    uint32_t bytes = 256;
    for (unsigned r = 0; r < 256; ++r) {
        if (used[r / 32] & (1u << (r % 32))) {
            bytes = (1 + r / 16) * 256;
            groups |= uint64_t(1) << (63 - r / 4);
            valid[r / 32] |= 15u << (r % 32 / 4 * 4);
        }
    }
    if (groups != FloatGroups(used) || bytes != FloatUploadBytes(groups))
        return false;
    for (unsigned w = 0; w < 8; ++w)
        if (UploadedRegisters(used[w]) != valid[w])
            return false;
    return true;
}

int main() {
    uint32_t used[8] = {};
    if (!Check(used))
        return 1;
    for (unsigned r = 0; r < 256; ++r) {
        used[r / 32] = 1u << (r % 32);
        if (!Check(used))
            return 1;
        used[r / 32] = 0;
    }
    std::mt19937 rng(12345);
    for (unsigned i = 0; i < 10000; ++i) {
        for (auto &word : used)
            word = i ? rng() : ~0u;
        if (!Check(used)) {
            std::fprintf(stderr, "Register mask mismatch at iteration %u\n", i);
            return 1;
        }
    }
}
