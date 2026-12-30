#include <vsag/vsag.h>

#include <algorithm>
#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iostream>
#include <numeric>
#include <random>
#include <vector>
using namespace std;
using Clock = chrono::steady_clock;
namespace vsag {
void
prepare_banks();
void
choose_bank(bool aligned);
bool
set_alignment_params(int code, int visit, int depth);
}  // namespace vsag
#ifdef NDEBUG
#error "Run with assertions enabled"
#endif
struct Config {
    int code, visit, depth;
    bool aligned;
};
int
main(int argc, char** argv) {
    if (argc != 4)
        return 1;
    ofstream result(argv[3]);
    result.exceptions(ios::failbit | ios::badbit);
    int N = atoi(argv[1]), R = atoi(argv[2]);
    constexpr int D = 256, K = 13000;
    assert(N >= K && R > 0);
    cerr << "VSAG " << vsag::version() << " N=" << N << " rounds=" << R << endl;
    string params =
        R"({"dim":256,"dtype":"float32","metric_type":"ip","use_old_serial_format":true,"index_param":{"ef_construction":100,"max_degree":16,"base_quantization_type":"sq8","use_elp_optimizer":true,"build_thread_count":2,"label_remap_type":"robin"}})";
    auto idx = vsag::Factory::CreateIndex("hgraph", params);
    if (!idx) {
        cerr << idx.error().message << endl;
        return 1;
    }
    auto index = idx.value();
    mt19937 rng(702), order(99);
    normal_distribution<float> normal;
    vector<float> centers(256 * D);
    for (auto& x : centers) x = normal(rng);
    auto gen = [&](float* p) {
        int z = rng() % 256;
        float norm = 0;
        for (int i = 0; i < D; i++) {
            p[i] = 0.55f * centers[z * D + i] + normal(rng);
            norm += p[i] * p[i];
        }
        for (int i = 0; i < D; i++) p[i] /= sqrtf(norm);
    };
    vector<float> db(size_t(N) * D);
    vector<int64_t> ids(N);
    iota(ids.begin(), ids.end(), 0);
    for (int i = 0; i < N; i++) gen(db.data() + i * D);
    auto ds = vsag::Dataset::Make()
                  ->NumElements(N)
                  ->Dim(D)
                  ->Ids(ids.data())
                  ->Float32Vectors(db.data())
                  ->Owner(false);
    auto t0 = Clock::now();
    cerr << "starting build" << endl;
    auto res = index->Build(ds);
    if (!res) {
        cerr << res.error().message << endl;
        return 2;
    }
    cerr << "Build seconds=" << chrono::duration<double>(Clock::now() - t0).count()
         << " rows=" << index->GetNumElements() << " failed=" << res.value().size() << endl;
    assert(index->GetNumElements() == N && res.value().empty());
    vector<Config> configs;
    ds.reset();
    vector<float>().swap(db);
    vector<int64_t>().swap(ids);
    vsag::prepare_banks();
    configs = {{1, 3, 4, false}, {1, 3, 4, true}, {4, 6, 4, false}, {4, 6, 4, true}};
    vector<float> q(D);
    string args =
        R"({"hgraph":{"ef_search":13000,"skip_ratio":0.7,"use_extra_info_filter":false}})";
    result << "r,pos,code,visit,depth,aligned,us" << endl;
    for (int r = -1; r < R; r++) {
        gen(q.data());
        auto query =
            vsag::Dataset::Make()->NumElements(1)->Dim(D)->Float32Vectors(q.data())->Owner(false);
        shuffle(configs.begin(), configs.end(), order);
        vector<int64_t> ref;
        vector<float> dist;
        int pos = 0;
        for (auto a : configs) {
            vsag::choose_bank(a.aligned);
            if (!vsag::set_alignment_params(a.code, a.visit, a.depth))
                return 5;
            auto t = Clock::now();
            auto x = index->KnnSearch(query, K, args);
            double us = chrono::duration<double, micro>(Clock::now() - t).count();

            if (!x) {
                cerr << x.error().message << endl;
                return 3;
            }
            auto o = x.value();
            assert(o->GetDim() == K);
            if (ref.empty()) {
                ref.assign(o->GetIds(), o->GetIds() + K);
                dist.assign(o->GetDistances(), o->GetDistances() + K);
                assert(is_sorted(dist.begin(), dist.end()));
            } else {
                assert(!memcmp(ref.data(), o->GetIds(), 8 * K));
                assert(!memcmp(dist.data(), o->GetDistances(), 4 * K));
            }
            if (r >= 0)
                result << r << "," << pos++ << "," << a.code << "," << a.visit << "," << a.depth
                     << "," << a.aligned << "," << us << "\n";
        }
        result.flush();
        if (r % 10 == 0)
            cerr << "completed " << r << endl;
    }
}
