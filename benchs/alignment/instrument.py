"""Instrument an isolated VSAG source export, never the production checkout."""
from pathlib import Path
import sys

root = Path(sys.argv[1]).resolve()
if (root / ".git").exists() or not (root / ".alignment-export").exists():
    sys.exit("Use run.sh to create a fresh source export")


def edit(path, pairs):
    path = root / path
    text = path.read_text()
    for old, new in pairs:
        if text.count(old) != 1:
            sys.exit(f"Unexpected source in {path}: {old}")
        text = text.replace(old, new)
    path.write_text(text)


edit("src/algorithm/hgraph.cpp", [
    ("namespace vsag {", '#include "impl/allocator/safe_allocator.h"\nnamespace vsag {\n#include "../../benchs/alignment/calibration.inc"'),
    ("optimizer_->Optimize(searcher_);", "alignment_searcher = searcher_.get();"),
])
edit("src/io/memory_block_io.h", [
    ("    void\n    update_by_block_size();",
     "    friend void prepare_banks();\n    void\n    update_by_block_size();"),
])
edit("src/io/memory_block_io.cpp", [
    ('#include <algorithm>', '#include <algorithm>\n#include <cstdio>\n#include <map>\n#include <mutex>\n#include <vector>'),
    ("namespace vsag {", 'namespace vsag {\n#include "../../benchs/alignment/banks.inc"'),
    ("    this->update_by_block_size();", """    this->update_by_block_size();
    std::lock_guard<std::mutex> lock(bank_mutex);
    banks.emplace(this, std::vector<BlockPair>{});"""),
    ("MemoryBlockIO::~MemoryBlockIO() {", """MemoryBlockIO::~MemoryBlockIO() {
    std::lock_guard<std::mutex> lock(bank_mutex);
    for (auto& p : banks.at(this)) {
        *p.slot = p.aligned;
        allocator_->Deallocate(p.original);
    }
    banks.erase(this);
    if (!use_aligned_allocations) {
        for (auto* ptr : blocks_) {
            allocator_->Deallocate(ptr);
        }
        return;
    }"""),
    ("    while (cur_block_size < new_block_count) {", """    while (cur_block_size < new_block_count) {
        if (!use_aligned_allocations) {
            auto* raw = static_cast<uint8_t*>(allocator_->Allocate(block_size_));
            if (!raw) throw std::bad_alloc();
            blocks_.emplace_back(raw);
            ++cur_block_size;
            continue;
        }"""),
])
with (root / "CMakeLists.txt").open("a") as cmake:
    cmake.write("""
add_executable (alignment_bench benchs/alignment/query.cpp)
target_link_libraries (alignment_bench PRIVATE vsag)
target_compile_options (alignment_bench PRIVATE -UNDEBUG)
""")
