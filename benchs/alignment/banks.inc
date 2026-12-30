// Included inside namespace vsag in the temporary MemoryBlockIO build.
// The graph is immutable once prepared. Switch only between serial queries.
struct BlockPair {
    uint8_t** slot;
    uint8_t* original;
    uint8_t* aligned;
};
static std::mutex bank_mutex;
static std::map<MemoryBlockIO*, std::vector<BlockPair>> banks;
static bool use_aligned_allocations = false;

__attribute__((visibility("default"))) void
choose_bank(bool aligned) {
    for (auto& entry : banks) {
        for (auto& pair : entry.second) {
            *pair.slot = aligned ? pair.aligned : pair.original;
        }
    }
}

__attribute__((visibility("default"))) void
prepare_banks() {
    use_aligned_allocations = true;
    size_t total = 0;
    for (auto& entry : banks) {
        auto* io = entry.first;
        auto& blocks = io->blocks_;
        if (blocks.empty()) {
            continue;
        }
        auto original = blocks;
        blocks.clear();
        io->check_and_realloc(original.size() * io->block_size_);
        std::fprintf(stderr,
                     "bank=%zu size=%zu block_size=%zu count=%zu\n",
                     total,
                     size_t(io->size_),
                     size_t(io->block_size_),
                     blocks.size());
        for (size_t i = 0; i < blocks.size(); ++i) {
            auto* dst = blocks[i];
            const auto n = std::min<uint64_t>(io->block_size_, io->size_ - i * io->block_size_);
            std::memcpy(dst, original[i], n);
            if (std::memcmp(dst, original[i], n) || uintptr_t(dst) % 64) {
                throw std::runtime_error("Incorrect block contents or alignment");
            }
            std::fprintf(stderr,
                         "block=%zu original_mod64=%zu new_raw_mod64=%zu aligned_mod64=%zu\n",
                         i,
                         uintptr_t(original[i]) % 64,
                         uintptr_t(dst - dst[-1]) % 64,
                         uintptr_t(dst) % 64);
            entry.second.push_back({&blocks[i], original[i], dst});
            ++total;
        }
    }
    if (!total) {
        throw std::runtime_error("No blocks found");
    }
}
