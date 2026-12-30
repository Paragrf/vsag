"""Summarize 160 paired HGraph queries. Run in the directory containing result.csv."""
import csv
import math
import statistics as st


def read_samples():
    with open("result.csv", newline="") as source:
        data = list(csv.DictReader(source))
    if len(data) != 640:
        raise ValueError(f"Expected 640 samples, found {len(data)}")
    times = {(c, a): [] for c in (1, 4) for a in (0, 1)}
    positions = {key: [] for key in times}
    for i, row in enumerate(data):
        code, aligned = int(row["code"]), int(row["aligned"])
        key = code, aligned
        ms = float(row["us"]) / 1000
        if (key not in times or int(row["visit"]) != {1: 3, 4: 6}[code]
                or int(row["depth"]) != 4 or not math.isfinite(ms) or ms <= 0
                or divmod(i, 4) != (int(row["r"]), int(row["pos"]))
                or len(times[key]) != i // 4):
            raise ValueError(f"Unexpected sample at CSV line {i + 2}")
        times[key].append(ms)
        positions[key].append(i % 4)
    return times, positions


def output(name, header, rows):
    with open(name + ".csv", "w", newline="") as dest:
        writer = csv.writer(dest, lineterminator="\n")
        print(header)
        writer.writerow(header.split())
        for row in rows:
            row = [round(x, 5) if isinstance(x, float) else x for x in row]
            writer.writerow(row)
            print(*row)


def gain(x, y):
    return 100 * (1 - y / x)


def main():
    times, positions = read_samples()
    summary, pairs, order = [], [], []
    for (code, aligned), samples in times.items():
        v = sorted(samples)
        summary.append([code, {1: 3, 4: 6}[code], aligned, st.mean(v), st.median(v),
                        v[151], v[158], v[-1], st.mean(v[8:-8])])
    for code in (1, 4):
        x, y = times[code, 0], times[code, 1]
        gains = [gain(a, b) for a, b in zip(x, y)]
        v = sorted(gains)
        # Central order statistics 68 and 93 for n = 160.
        pairs.append([code, st.median(v), v[67], v[-68], sum(g > 0 for g in gains),
                      st.median(gains[:80]), st.median(gains[80:]),
                      st.median(a - b for a, b in zip(x, y)),
                      gain(st.mean(x), st.mean(y)), gain(st.median(x), st.median(y))])
        for first in (0, 1):
            subset = [g for i, g in enumerate(gains)
                      if positions[code, first][i] < positions[code, 1 - first][i]]
            order.append([code, first, len(subset), st.median(subset),
                          sum(g > 0 for g in subset)])
    output("summary", "code visit aligned mean_ms p50_ms p95_ms p99_ms max_ms trimmed_mean_ms",
           summary)
    output("paired", "code gain_pct low_pct high_pct wins first80_pct last80_pct "
           "median_saved_ms mean_gain_pct p50_gain_pct", pairs)
    output("order", "code aligned_first n median_gain_pct wins", order)


if __name__ == "__main__":
    main()
