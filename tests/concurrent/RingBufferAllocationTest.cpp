// Heap use of the ring consumers. AllocCounter.h replaces global new, so this is an executable of its own.
#include "AllocCounter.h"

#include <gtest/gtest.h>

#include <climits>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <stdexcept>

#include "concurrent/agrona/AgronaRingBufferDescriptor.h"
#include "concurrent/agrona/M2ORingBuffer.h"
#include "concurrent/agrona/O2ORingBuffer.h"

namespace rb = agrona::concurrent::ringbuffer;

namespace {

constexpr std::size_t kLength = 1024 + rb::AgronaRingBufferDescriptor::TRAILER_LENGTH;

template <class Ring>
struct RingBufferAllocationTest : ::testing::Test {
    RingBufferAllocationTest() : memory(zeroed()), ring(memory, kLength) {}
    ~RingBufferAllocationTest() override { std::free(memory); }

    static std::uint8_t* zeroed() {
        auto* p = static_cast<std::uint8_t*>(std::aligned_alloc(64, kLength));
        std::memset(p, 0, kLength);
        return p;
    }

    void writeFive() {
        for (int i = 0; i < 5; ++i) {
            const auto index = ring.tryClaim(1, sizeof(std::uint64_t));
            ASSERT_GE(index, 0);
            ring.commit(index);
        }
    }

    std::uint8_t* memory;
    Ring ring;
};

using Rings = ::testing::Types<rb::M2ORingBuffer, rb::O2ORingBuffer>;
TYPED_TEST_SUITE(RingBufferAllocationTest, Rings);

TYPED_TEST(RingBufferAllocationTest, ReadAllocatesNothingRegression) {
    int records = 0;
    auto handler = [&](std::int32_t, agrona::concurrent::AgronaAtomicBuffer&, std::int32_t, std::int32_t) {
        ++records;
    };
    for (const int written : {0, 5}) {
        if (written > 0) this->writeFive();
        records = 0;
        int n = -1;
        std::int64_t allocations = -1;
        {
            common::testing::AllocScope scope;
            n = this->ring.read(handler, INT_MAX);
            allocations = scope.count();
        }
        EXPECT_EQ(allocations, 0) << written << " records";
        EXPECT_EQ(n, written);
        EXPECT_EQ(records, written);
    }
}

TYPED_TEST(RingBufferAllocationTest, AThrowingHandlerStillConsumesWhatWasReadRegression) {
    this->writeFive();
    int records = 0;
    auto failsOnThird = [&](std::int32_t, agrona::concurrent::AgronaAtomicBuffer&, std::int32_t, std::int32_t) {
        if (++records == 3) throw std::runtime_error("handler");
    };
    EXPECT_THROW((void)this->ring.read(failsOnThird, INT_MAX), std::runtime_error);
    auto count = [](std::int32_t, agrona::concurrent::AgronaAtomicBuffer&, std::int32_t, std::int32_t) {};
    EXPECT_EQ(this->ring.read(count, INT_MAX), 2);
}

}  // namespace
