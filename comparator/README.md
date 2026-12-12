# External Comparator Reproduction (`rilianx/Metasolver` `BSG_CLP --fsb`)

> **License Boundary (`GPLv3`, Mere Aggregation):** The patch in this subdirectory (`public-metasolver-fsb-v1.0.0.patch`) is a unified diff against the third-party upstream repository [`https://github.com/rilianx/Metasolver`](https://github.com/rilianx/Metasolver) at commit `79c8e67ee16e960aaeaa8606667ffa92ac709a55` (also referenced in open upstream issue [`rilianx/Metasolver#5`](https://github.com/rilianx/Metasolver/issues/5)). Because `Metasolver` is licensed under the **GNU General Public License v3.0** (`LICENSE.GPLv3`), this patch file is distributed strictly under **GPLv3** for external benchmark reproduction only. None of the clean-room MIT-licensed solver or verifier files (`src/clp_neon_ab.cpp`, `src/clp_neon_ab_scaled.cpp`, `verify/verify_sol_cleanroom.py`) link against, `#include`, or derive from `Metasolver`.

---

## 1. Upstream Base Commit & Patch Summary

- **Upstream Repository:** `https://github.com/rilianx/Metasolver`
- **Upstream Commit (`master`):** `79c8e67ee16e960aaeaa8606667ffa92ac709a55`
- **Upstream Issue Reference:** `https://github.com/rilianx/Metasolver/issues/5` (open issue; no upstream reply)
- **Patch File:** `comparator/public-metasolver-fsb-v1.0.0.patch` (`SHA-256: be97c556d21a18ca2b732f072c19faf85745f39969c504fd111df18e69d80a03`)

The patch applies three small, auditable changes to unmodified upstream commit `79c8e67ee16e960aaeaa8606667ffa92ac709a55`:

1. **Machine-Readable `--out_sol` / `--show_layout` Leaf-Box Exporter (`problems/clp/main_clp.cpp`):**
   Traverses the nested `AABB` block hierarchy of `best.cont` and writes one exact integer container-relative `BOX item x y z length width height` line per packed box in the same `.sol` format consumed by `verify/verify_sol_cleanroom.py`, failing closed if the emitted leaf count differs from `best.cont->n_boxes`.
2. **4-Argument Virtual-Dispatch Signature Repair (`problems/clp/objects2/Block.h`, `problems/clp/objects2/Block_fsb.cpp`):**
   Base `Block::create_new_blocks` takes 4 arguments (`b2, min_fr, max_dim, wmax=0.0`), whereas upstream `Block_fsb::create_new_blocks` declared only 3 arguments (`b2, min_fr, max_dim`), silently hiding the virtual override so `--fsb` fell back to non-FSB `Block` construction and crashed (`SIGSEGV`, `30/30` crashes on the 150s control exam). Adding `, double wmax=0.0) const override` restores dynamic dispatch to `Block_fsb`.
3. **1-Line Z-Stacking Full-Support Fix (`problems/clp/objects2/Block_fsb.cpp`, line 82 -> 87):**
   In `case 2:` (vertical Z-stacking of `b2` onto `b1`'s top support rectangle `pa_l × pa_w`), upstream wrote:
   ```cpp
   if(b1->pa_l >= b2->pa_l && b1->pa_w >= b2->pa_w)
   ```
   checking `b2`'s *top* support area instead of `b2`'s *bottom* footprint (`getL() × getW()`), allowing `b2` to overhang `b1` whenever `b2` narrowed toward its top (`6/30` invalid packings on the 150s control exam; `4/160` on the 30s strided exam). Replacing that line with:
   ```cpp
   if(b1->pa_l >= b2->getL() && b1->pa_w >= b2->getW())
   ```
   restores `100%` cleanroom full-support validity (`30/30` on control, `1,600/1,600` on Full-1600, `150/150` on Studio-150s) with negligible utilization shift (`-0.0046 pp` on the 30-instance control).

---

## 2. Reproducible Build Commands (Linux x86_64 & macOS arm64)

Clone upstream `rilianx/Metasolver`, check out exact commit `79c8e67ee16e960aaeaa8606667ffa92ac709a55`, and apply `public-metasolver-fsb-v1.0.0.patch` (pass `--ignore-whitespace` because upstream `Block.h` uses CRLF line endings):

```bash
git clone https://github.com/rilianx/Metasolver.git
cd Metasolver
git checkout 79c8e67ee16e960aaeaa8606667ffa92ac709a55
git apply --ignore-whitespace /path/to/ainders-3dclp-fs-alns/comparator/public-metasolver-fsb-v1.0.0.patch
```

Because the upstream repository checks in legacy precompiled Bullet `.a` archives that do not match modern macOS Mach-O (`arm64`) or PIE toolchains, build the three required Bullet 2.80 static libraries from `lib/bullet-2.80` first, then build `BSG_CLP`:

### macOS (`arm64` / Apple Silicon — used for Studio `150s` & MacBook `150s` confirmatory runs)

```bash
PUB="$PWD"
cmake -S "$PUB/lib/bullet-2.80" -B "$PUB/lib/bullet-2.80/build-macos" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DBUILD_DEMOS=OFF -DBUILD_EXTRAS=OFF -DBUILD_CPU_DEMOS=OFF \
  -DUSE_GLUT=OFF -DUSE_GRAPHICAL_BENCHMARK=OFF -DINSTALL_LIBS=OFF
cmake --build "$PUB/lib/bullet-2.80/build-macos" --parallel 1 \
  --target LinearMath BulletCollision BulletDynamics

BLD="$PUB/lib/bullet-2.80/build-macos/src"
cmake -S "$PUB" -B "$PUB/build" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DCMAKE_EXE_LINKER_FLAGS="-L$BLD/BulletCollision -L$BLD/BulletDynamics -L$BLD/LinearMath"
cmake --build "$PUB/build" --parallel 1 --target BSG_CLP
```

### Linux (`x86_64` — used for Colab `AMD EPYC 7B12` Full-1600 `30s`, Pilot-`150s`, and Off-`BR`/`EUR-Pallet` runs)

```bash
PUB="$PWD"
cmake -S "$PUB/lib/bullet-2.80" -B "$PUB/lib/bullet-2.80/build-linux" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DCMAKE_C_FLAGS="-O3 -fno-pie" -DCMAKE_CXX_FLAGS="-O3 -fno-pie" \
  -DBUILD_DEMOS=OFF -DBUILD_EXTRAS=OFF -DBUILD_CPU_DEMOS=OFF \
  -DUSE_GLUT=OFF -DUSE_GRAPHICAL_BENCHMARK=OFF -DINSTALL_LIBS=OFF
cmake --build "$PUB/lib/bullet-2.80/build-linux" --parallel 4 \
  --target LinearMath BulletCollision BulletDynamics

BLD="$PUB/lib/bullet-2.80/build-linux/src"
cmake -S "$PUB" -B "$PUB/build-linux" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  -DCMAKE_CXX_FLAGS="-O3 -fno-pie" \
  -DCMAKE_EXE_LINKER_FLAGS="-no-pie -L$BLD/BulletCollision -L$BLD/BulletDynamics -L$BLD/LinearMath"
cmake --build "$PUB/build-linux" --parallel 4 --target BSG_CLP
```

---

## 3. Exact Single-Thread Benchmark Invocation

Note that upstream `BSG_CLP` uses **0-based** `-i` instance indexing (`-i 0` corresponds to `BR` 1-based instance `#1`), whereas `clp_neon_ab` and `verify_sol_cleanroom.py` use **1-based** `--inst-index` / `--inst` (`1..100`):

```bash
# Example: Solve BR10 instance #7 (0-based -i 6) at 150s CPU search budget under 100% full support (--fsb)
# (On Linux x86_64, replace ./build/BSG_CLP with ./build-linux/BSG_CLP)
env OMP_NUM_THREADS=1 OPENBLAS_NUM_THREADS=1 MKL_NUM_THREADS=1 VECLIB_MAXIMUM_THREADS=1 \
  ./build/BSG_CLP /path/to/BR10.txt \
  -f BR --min_fr 0.98 --seed 1 -i 6 -t 150 --fsb \
  --out_sol BR10_i7_metasolver.sol

# Verify with our zero-shared-code exact integer verifier (1-based --inst 7)
python3 /path/to/ainders-3dclp-fs-alns/verify/verify_sol_cleanroom.py \
  --br-file /path/to/BR10.txt --inst 7 --sol BR10_i7_metasolver.sol
```
