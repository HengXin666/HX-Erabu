#!/usr/bin/env bash
# Folder listing baseline: makes ROOT/n1k, n10k, n100k (empty files with mixed extensions, a few subfolders,
# long Chinese names, some hidden), then runs `hx-erabu bench --list` on each and keeps the CSV in OUT.
#   scripts/bench-list.sh <hx-erabu binary> [ROOT=/tmp/erabu-bench] [OUT=ROOT/results] [RUNS=5]
# Each folder runs in its own process so peak RSS is that folder's. Warm page cache (the files were just made).
set -euo pipefail
BIN=${1:?usage: bench-list.sh <hx-erabu> [root] [out] [runs]}
ROOT=${2:-/tmp/erabu-bench}
OUT=${3:-$ROOT/results}
RUNS=${4:-5}
mkdir -p "$ROOT" "$OUT"

python3 - "$ROOT" <<'EOF'
import os, sys, random
root = sys.argv[1]
exts = ["jpg", "png", "txt", "md", "pdf", "cpp", "h", "rs", "py", "json", "mp4", "mkv", "zip", "tar.gz",
        "docx", "xlsx", "svg", "webp", "log", "html", "", "o", "pyc"]
words = ["旅行记录", "会议纪要", "项目计划书", "年终总结与来年展望", "截图", "照片备份", "合同扫描件最终版", "设计稿"]
for n, label in ((1000, "n1k"), (10000, "n10k"), (100000, "n100k")):
    d = os.path.join(root, label)
    stamp = os.path.join(d, ".done")
    if os.path.exists(stamp):
        continue
    os.makedirs(d, exist_ok=True)
    rnd = random.Random(n)
    subdirs = max(5, n // 500)
    for i in range(subdirs):
        os.makedirs(os.path.join(d, f"dir {i:04d}" if i % 3 else f"目录_{rnd.choice(words)}_{i}"), exist_ok=True)
    for i in range(n - subdirs):
        ext = exts[i % len(exts)]
        if i % 10 == 0:   # long Chinese names
            base = "_".join(rnd.choice(words) for _ in range(4)) + f"_{i}"
        elif i % 50 == 1:
            base = f".hidden_{i}"
        else:
            base = f"IMG_{i}" if ext in ("jpg", "png", "webp") else f"file{i} v{rnd.randint(1, 30)}"
        name = base + ("." + ext if ext else "")
        with open(os.path.join(d, name), "wb") as f:
            if i % 7 == 0:
                f.truncate(rnd.randint(1, 1 << 20))
        t = 1700000000 + rnd.randint(0, 50_000_000)
        os.utime(os.path.join(d, name), (t, t))
    open(stamp, "w").close()
EOF

for label in n1k n10k n100k; do
    QT_QPA_PLATFORM=offscreen "$BIN" bench --list "$ROOT/$label" --runs "$RUNS" | tee "$OUT/list-$label.csv"
done
