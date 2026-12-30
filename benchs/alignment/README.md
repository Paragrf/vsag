# HGraph 的 64B 内存块对齐实验

在 Apple M3 的 Linux ARM64 虚拟机上，同图逐查询比较 200 万条向量，默认预取参数下的配对中位延迟降幅为 **20.07%**，预取参数改为 (4, 6, 4) 后为 **27.87%**。实验同时对齐向量编码和图邻接表。线上 OB 使用自己的 allocator，机器、并发、数据分布和指令集也不同，需在目标机器验证。

## 1. 在 Linux 上复测

在仓库根目录运行。需要与正常构建 VSAG 相同的 C++ 工具链及三方依赖、CMake 3.18+、Git、Bash、Python 3.8+ 和 tar。建议至少留出 6 GiB 可用内存用于运行测试，并为编译准备足够的磁盘空间。源码构建可能下载依赖。

```bash
git switch v0.18.10-paragrf
git pull --ff-only origin v0.18.10-paragrf
git rev-parse HEAD
lscpu
getconf LEVEL1_DCACHE_LINESIZE
free -h
JOBS=4 bash benchs/alignment/run.sh
```

脚本只读取当前 HEAD 的已提交文件，在独立临时目录导出源码，加入对照测试所需的钩子，编译 Release 版 VSAG 和测试程序。可通过 TMPDIR 指定可执行且有足够空间的目录。JOBS 仅控制编译并行度。额外的 CMake 参数可以传给 run.sh。导出的源码没有 Git 元数据，库版本字符串可能为 unknown，请以 revision.txt 为准。

**不要部署临时目录里的库。** 该版本只用于单索引、单查询线程的对照实验。正式部署须使用正常源码构建的库。默认构建不会编译本目录中的测试代码，也不会修改 ELP 或预取参数。

脚本开头打印 Results in 路径。先在 16,384 条小图上做两轮校验，然后在 200 万条图上跑正式测试。可从另一个终端对该目录执行以下命令。

```bash
tail -f run.log
wc -l result.csv
cat revision.txt summary.csv paired.csv order.csv
```

正式测试应有 641 行 CSV，含表头。检查 run.log 中 rows=2000000、failed=0 和各块 aligned_mod64=0。original_mod64 是原始分配返回地址对 64 取余，new_raw_mod64 是申请额外空间后的原始余数。若原始地址已经全部对齐，实验只能比较两套相同对齐方式的内存块。

建议同一机器独立构图至少三次。可复用临时构建目录的程序。以下命令在 Results in 目录运行，保留每一轮结果。

```bash
set -e
base=$PWD
for run in 2 3; do
  mkdir "repeat-$run"
  (
    cd "repeat-$run"
    OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 \
      "$base/build/alignment_bench" 2000000 160 result.csv 2>run.log
    python3 "$base/src/benchs/alignment/report.py"
  )
done
```

记录 CPU 型号、NUMA 绑定、编译参数和内存压力。可在固定 NUMA 节点、空闲机器上先跑单线程，再用业务并发验证。不要同时启动多份构图来模拟并发。

## 2. 方案和正确性

| 变量 | 设置 |
|---|---|
| 数据 | 200 万条，256 维，256 个高斯中心，0.55 × 中心 + 标准正态噪声，L2 归一化 |
| 距离和索引 | IP，HGraph，SQ8，max_degree=16，ef_construction=100，双线程构图 |
| 搜索 | K=ef_search=13000，skip_ratio=0.7，无业务过滤，单线程逐条调用 KnnSearch |
| 预取 | 编码步长、visited 步长、编码深度依次为 (1,3,4) 或 (4,6,4) |
| 种子 | 数据和查询 702，配置顺序 99。不同标准库的随机分布实现和双线程构图可能使跨机器结果不同 |
| 样本 | 每组预热一次，160 条查询 × 4 组，逐查询打乱配置顺序 |

1. 按原始分配方式建一张图。释放输入后，使用新分配逻辑为该图的所有 MemoryBlockIO 块准备对齐副本，复制并逐字节比对。
2. 保留两套块，在查询外切换指针。两组共用修正后的块尾判断，隔离对齐效果。每个块额外申请 64 字节，起始地址前一字节保存 1～64 的偏移，释放时交还原指针。序列化格式不变。64B 保证针对块起点，256B SQ8 的块内步长可保持对齐，68B 邻接表的每一行不一定对齐。
3. 保留 ELP 的 SetMockParameters 绑定，以手动 SetRuntimeParameters 代替自动调参。不启用提前预取或删除 rid 的实验改动。计时只包含 KnnSearch。
4. 每条查询检查返回数量、距离升序和四组 ID、float 距离逐字节相同。任一断言失败应停止。没有以暴力搜索评估绝对召回率。

## 3. 本机参考数据

原始 [640 条计时](m3/result.csv) 和 [块偏移](m3/blocks.txt) 来自 Apple M3，宿主缓存行 128B，Colima Linux ARM64 虚拟机 2 vCPU、3906 MiB、无 swap。原实验使用基于 39afdfa2 的 MemoryBlockIO 测试编译单元和 OB 开发依赖包 vsag-1.2.0-522026072114 静态库，版本函数返回 38d8491。以链接器 wrap 接管 ELP。仓库脚本改为在源码副本中接管同一调用，方便 x86 Linux 构建，不依赖预编译包的 C++ 符号。下表记录原实验，未在 x86 上复测。

全部 7 个块的原始余数为 16，对齐后均为 0。块大小 128 MiB，编码区分配了 5 块，其中最后一块包含扩容结束标记，图区域分配了 2 块。构图 524.858 秒，失败 0 条。

| 预取参数 | 64B 对齐 | AVG ms | P50 ms | P95 ms | P99 ms | 两端各去 5% 均值 ms |
|---|---|---:|---:|---:|---:|---:|
| 1,3,4 | 否 | 29.91 | 26.00 | 44.38 | 73.03 | 27.09 |
| 1,3,4 | 是 | 25.28 | 20.83 | 33.14 | 118.16 | 21.58 |
| 4,6,4 | 否 | 37.11 | 25.31 | 36.61 | 527.90 | 26.17 |
| 4,6,4 | 是 | 21.30 | 18.21 | 26.09 | 77.46 | 18.76 |

| 预取参数 | 配对中位降幅 | 约 95% 区间 | 更快次数 | 原始组先跑 | 对齐组先跑 |
|---|---:|---:|---:|---:|---:|
| 1,3,4 | 20.07% | 19.44%～20.62% | 148/160 | 20.18% | 19.74% |
| 4,6,4 | 27.87% | 27.66%～28.36% | 155/160 | 27.90% | 27.81% |

复算命令为 `(cd benchs/alignment/m3 && python3 ../report.py)`。summary.csv 用最近秩计算 P95/P99。paired.csv 对相同查询计算 100 × (原始耗时 − 对齐耗时) / 原始耗时，取中位数，正值表示提速。区间取 160 个降幅排序后的第 68 和 93 项，基于独立同分布连续样本假设，未校正系统负载相关性。order.csv 按前后执行顺序分组。

最大样本为 1118.75 ms。默认预取组的 P99 从 73.03 ms 增至 118.16 ms，不能据此认为尾延迟一定改善。优先看跨轮的配对中位数和胜率，再用长时间压测判断 P99。

## 4. 生产库验证和 OB 实测

在正常的 VSAG 工作树构建并运行定向测试。建议使用与部署相同的编译选项和 ABI。

```bash
cmake -S . -B build-align-ut -DCMAKE_BUILD_TYPE=Release -DENABLE_TESTS=ON -DENABLE_EXAMPLES=OFF
cmake --build build-align-ut --target unittests -j 4
./build-align-ut/tests/unittests '[MemoryBlockIO]'
```

- 对照原始基线 39afdfa27ed91b3b892c014a6cd172bdb25cdd6e 和包含生产补丁的提交。每次使用独立构建目录。保持 OB 版本、allocator、VSAG ABI、编译器、指令集、预取参数、ELP 开关一致。正式包只引入块对齐和块末尾直接读取修正。
- 先确认 observer 实际链接了新包并重新加载索引。若需确认 OB 原始偏移，在独立诊断构建中只对块分配采样，记录 ptr 和 aligned 的 uintptr_t 值对 64 取余、block_size、块数，不在每次查询路径打印。独立基准的偏移不代表 ObVsagMemContext。
- 对同一索引快照和查询集，先测单分区，再测 6 分区 PARALLEL(6)。分别固定 10 进程、16 进程，每组预热后持续至少 120 秒，交替新旧版本并重复三轮。保持 leader 分布、NUMA、路由和后台负载一致。单独记录 COUNT_ONLY 和返回真实结果的延迟。用返回 ID 和距离的查询抽样检查结果，COUNT_ONLY 无法校验顺序和召回。
- 汇总 QPS、P50、P95、P99、超时、可用的向量检索打点及同一采样窗口的 cycles/query、cache-misses/query。使用相同的 worker 选择和样本口径，分别对比检索耗时和端到端耗时。出现结果不一致或可重复的尾延迟回退时，保留对应 trace 和旧版包，先排查再推广。
