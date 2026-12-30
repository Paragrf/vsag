
// Copyright 2024-present the vsag project
//
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//
//     http://www.apache.org/licenses/LICENSE-2.0
//
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "memory_block_io.h"

#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <memory>

#include "basic_io_test.h"
#include "impl/allocator/safe_allocator.h"

using namespace vsag;

auto block_memory_io_block_sizes = {1023, 4096, 123123, 1024 * 1024};

TEST_CASE("MemoryBlockIO Read and Write Test", "[ut][MemoryBlockIO]") {
    auto allocator = SafeAllocator::FactoryDefaultAllocator();
    for (auto block_size : block_memory_io_block_sizes) {
        auto io = std::make_unique<MemoryBlockIO>(block_size, allocator.get());
        TestBasicReadWrite(*io);
    }
}

TEST_CASE("MemoryBlockIO Serialize and Deserialize Test", "[ut][MemoryBlockIO]") {
    auto allocator = SafeAllocator::FactoryDefaultAllocator();
    for (auto block_size : block_memory_io_block_sizes) {
        auto wio = std::make_unique<MemoryBlockIO>(block_size, allocator.get());
        auto rio = std::make_unique<MemoryBlockIO>(block_size, allocator.get());
        TestSerializeAndDeserialize(*wio, *rio);
    }
}

TEST_CASE("MemoryBlockIO aligns blocks and keeps boundary reads in place", "[ut][MemoryBlockIO]") {
    auto allocator = SafeAllocator::FactoryDefaultAllocator();
    constexpr uint64_t block_size = 1024;
    constexpr uint64_t code_size = 256;
    MemoryBlockIO io(block_size, allocator.get());
    uint8_t data[3 * block_size]{};
    data[block_size - 1] = 17;
    data[block_size] = 42;
    io.Write(data, sizeof(data), 0);
    for (uint64_t offset = 0; offset < sizeof(data); offset += code_size) {
        bool need_release = false;
        const auto* code = io.Read(code_size, offset, need_release);
        REQUIRE(code != nullptr);
        REQUIRE_FALSE(need_release);
        REQUIRE(reinterpret_cast<uintptr_t>(code) % 64 == 0);
    }
    bool need_release = false;
    const auto* cross = io.Read(2, block_size - 1, need_release);
    REQUIRE(cross != nullptr);
    REQUIRE(need_release);
    REQUIRE(cross[0] == 17);
    REQUIRE(cross[1] == 42);
    io.Release(cross);
}
