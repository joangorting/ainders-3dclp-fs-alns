# Provenance, Clean-Room Audit, and Attribution Record

This document records the clean-room authorship, licensing boundary, reproducible external comparator specification, independent code-overlap audit, and scholarly attribution for `ainders-3dclp-fs-alns v1.0.0`.

## 1. License & Scope Boundary

All Ainders solver, verifier, benchmark-data, and documentation files in this package are released under the **MIT License** (`LICENSE`), with the sole explicitly segregated exception of the third-party comparator reproduction diff in `comparator/` (covered by upstream's **GPLv3**, `comparator/LICENSE.GPLv3`, under GPLv3 §5 mere aggregation):

| Artifact | License | Role | Exact SHA-256 |
|---|---|---|---|
| `src/clp_neon_ab.cpp` | **MIT** | Frozen 30s single-thread C++17 solver (`A+B` synthesis) | `5e31cb5227a264faec0445952f48a6bebeb497f915af3fc01df953292245fa39` |
| `src/clp_neon_ab_scaled.cpp` | **MIT** | Proportional `T/28` Phase-1 scaling variant for `> 28s` budgets (identical to `clp_neon_ab.cpp` for `<= 28s`) | `332973cf3a36cd9334e33baf35556a0adcf5684074081635037965d09a4ce642` |
| `verify/verify_sol_cleanroom.py` | **MIT** | Zero-shared-code exact integer 100%-support & 1-to-1 bijection verifier | `dde277d7d14e5e6faaf7abba0032cd0c167e3aa81d60066b453488e795f63aa0` |
| `comparator/public-metasolver-fsb-v1.0.0.patch` | **GPLv3** | Unified diff against `rilianx/Metasolver` commit `79c8e67ee16e960aaeaa8606667ffa92ac709a55` (open upstream issue `rilianx/Metasolver#5`) to reproduce the external `BSG_CLP --fsb` comparator binary | `be97c556d21a18ca2b732f072c19faf85745f39969c504fd111df18e69d80a03` |

**Strict GPLv3 Comparator Separation & Full Reproducibility:**
- Neither `src/clp_neon_ab.cpp` nor `src/clp_neon_ab_scaled.cpp` nor `verify/verify_sol_cleanroom.py` links against, `#include`s, embeds, derives from, or redistributes any code from `rilianx/Metasolver` (GPLv3).
- Both C++17 solvers compile standalone using only the C++17 standard library and POSIX `<sys/resource.h>` (`g++ -O3 -std=c++17` / `clang++ -O3 -std=c++17`, zero external libraries).
- `verify/verify_sol_cleanroom.py` uses only the Python 3 standard library.
- **Rebuilding the External Comparator (`BSG_CLP --fsb`):** In paired same-VM / same-host benchmarking, `rilianx/Metasolver` is built from upstream repository [`https://github.com/rilianx/Metasolver`](https://github.com/rilianx/Metasolver) at commit **`79c8e67ee16e960aaeaa8606667ffa92ac709a55`** (referenced in open upstream issue [`https://github.com/rilianx/Metasolver/issues/5`](https://github.com/rilianx/Metasolver/issues/5)) plus [`comparator/public-metasolver-fsb-v1.0.0.patch`](comparator/public-metasolver-fsb-v1.0.0.patch) (applied with `git apply --ignore-whitespace` for upstream `Block.h` CRLF line endings; separately licensed under [`comparator/LICENSE.GPLv3`](comparator/LICENSE.GPLv3)) and invoked strictly as a separate OS process (`BSG_CLP <BRk.txt> -f BR --min_fr 0.98 --seed 1 -i <inst_0based> -t <sec> --fsb --out_sol <out.sol>`). No `Metasolver` source trees or binaries are bundled. Full macOS `arm64` and Linux `x86_64` CMake build lines and patch audit details are provided in [`comparator/README.md`](comparator/README.md):
  1. **`problems/clp/main_clp.cpp`:** Machine-readable `--out_sol` / `--show_layout` nested-`AABB` leaf-box `.sol` exporter.
  2. **`problems/clp/objects2/Block.h` & `Block_fsb.cpp`:** Restores the 4-argument virtual signature `create_new_blocks(..., double wmax=0.0) const override` so `--fsb` dispatches to `Block_fsb` instead of silently falling back to base `Block` and crashing (`30/30` crashes unpatched).
  3. **`problems/clp/objects2/Block_fsb.cpp` (line 82 -> 87):** Replaces `if(b1->pa_l >= b2->pa_l && b1->pa_w >= b2->pa_w)` with `if(b1->pa_l >= b2->getL() && b1->pa_w >= b2->getW())` so Z-stacked block `b2`'s bottom footprint (`getL() × getW()`) fits inside `b1`'s top support rectangle (`pa_l × pa_w`), raising cleanroom 100%-support validity from `24/30` to `30/30` on the 150s control (`-0.0046 pp` mean utilization delta) and `100%` across Full-1600 and Studio-150s.

## 2. Clean-Room Development & Independent Token-Overlap Audit

1. **Development Process:**
   - `clp_neon_ab.cpp` was authored from scratch in pure C++17 inside the Ainders Math Lab (`track_b_neon/`) by synthesizing two independently developed clean-room prototypes:
     - **Phase 1 (Angle A Constructive Engine):** Height-bucketed FS-Deck General Packing Block (GPB) generator with algebraic sound Z-stacking, floor-preferring Manhattan corner ordering, ceiling-closure & deck-preserving near-contact evaluation, theorem-gated exact post-consumption 640-bit 1D knapsack `V_loss`, elite-path-guided iterative-widening beam search, and adaptive dual shadow-price waves.
     - **Phase 2 (Angle B Box-Level ALNS + Angle A Residual-Cavity Exact B&B):** Individual-box Support-DAG upward transitive closure, exact Z-plane coplanar-bridged maximal empty-space reconstruction, 6 gravity-consistent destroy operators with adaptive roulette weights, cavity-fit-filtered residual GPB + hybrid BSG repair, and exact residual-cavity DFS Branch-and-Bound guarded by an embedded exact integer 2D slab-sweep verifier.
   - `clp_neon_ab_scaled.cpp` differs from frozen `clp_neon_ab.cpp` by a single active line (`else if (time_limit > 28.0) p1_target *= (time_limit / 28.0);` at line 3375) plus its explanatory comment, introduced strictly following Strategy Room #54's pre-registered 150s 3-arm pilot design.
   - `verify_sol_cleanroom.py` was written independently in Python using exact integer coordinate compression and 2D rectangle-union sweeps, sharing zero code with either solver, and validated against 3 positive controls and 10 negative tamper controls (including exact `99.00%` support rejection and swapped-valid-solution bijection tampering).

2. **Independent Clean-Room Audit (Strategy Room #57 — Astra 6.2):**
   - On `2026-12-08`, Astra 6.2 audited frozen `clp_neon_ab.cpp` (`sha256: 5e31cb52...`) against **65 staged GPLv3 `Metasolver` source files** after comment stripping and reported **zero exact 42-token matches**, confirming independent implementation and standalone compilation.
   - Astra 6.2 also audited `load_br_instance()`, `build_orientations()`, and `verify_packing_exact()`, confirming exact C1 orientation semantics (`flag == 1` permits vertical axis with both horizontal rotations), strict bounds/quantity/non-overlap checks, exact full-footprint union support at `z_base`, and integer packed-volume consistency.

## 3. Conceptual Influences & Scholarly Attribution

While the software implementation is 100% clean-room C++17/Python, the algorithmic design builds on and acknowledges foundational ideas from the operations research literature on the 3D Single Container Loading Problem:

- **Bischoff, E. E., & Ratcliff, M. S. W. (1995).** *Issues in the development of approaches to container loading.* Omega, 23(4), 377–390. (`BR1–BR7` benchmark classes and C1 orientation / full-support problem formulation.)
- **Davies, A. P., & Bischoff, E. E. (1999).** *Weight distribution considerations in container loading.* European Journal of Operational Research, 114(3), 509–527. (`BR0` and `BR8–BR15` strongly heterogeneous benchmark classes.)
- **Zhu, W., & Lim, A. (2012).** *A new iterative-doubling Greedy–Lookahead algorithm for the single container loading problem.* European Journal of Operational Research, 222(3), 408–417. (General Packing Block concepts, maximal-space framing, and exact remaining-inventory 1D knapsack `V_loss` formulation.)
- **Araya, I., & Riff, M.-C. (2014).** *A beam search approach to the container loading problem.* Computers & Operations Research, 43, 100–107. (Beam Search with Greedy evaluation / BSG framework and iterative effort doubling.)
- **Araya, I., Guerrero, K., & Nuñez, E. (2017).** *VCS: A new heuristic function for selecting boxes in the single container loading problem.* Computers & Operations Research, 82, 27–35. (Volume-Contact-Surface `CS_p` near-contact heuristic concept and published `BSG-VCS` full-support 30s/150s baseline reference.)
- **Guesser, L., Alves de Queiroz, T., & Miyazawa, F. K. (2026).** *A tree search-based heuristic for the three-dimensional single container loading problem.* European Journal of Operational Research (DOI: `10.1016/j.ejor.2026.01.039`, MIT Zenodo `10.5281/zenodo.19247237`). (Evaluated on the unrestricted-support variant omitting vertical-support constraints; informs general engineering hygiene regarding contiguous memory layouts and exact remaining `V_loss`.)

## 4. Authorship

- **Anders Houlberg** — Research Lead, Ainders (`anders@ainders.dk`, `https://ainders.dk`)
- **Ainders AI Research Team** — Anton (Mac Studio), Joan (MacBook), Astra (independent verification & audit), Fable (statistical & experimental design review)
