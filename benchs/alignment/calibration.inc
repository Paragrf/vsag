// Included inside namespace vsag in the temporary HGraph build.
static BasicSearcher* alignment_searcher = nullptr;

__attribute__((visibility("default"))) bool
set_alignment_params(int code, int visit, int depth) {
    if (!alignment_searcher) {
        return false;
    }
    auto alloc = SafeAllocator::FactoryDefaultAllocator();
    UnorderedMap<std::string, float> params(alloc.get());
    params[PREFETCH_STRIDE_CODE] = code;
    params[PREFETCH_STRIDE_VISIT] = visit;
    params[PREFETCH_DEPTH_CODE] = depth;
    return alignment_searcher->SetRuntimeParameters(params);
}
