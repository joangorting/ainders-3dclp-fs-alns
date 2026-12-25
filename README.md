# `ainders-3dclp-fs-alns` (`v1.0.0`)

Clean-room **MIT-licensed** C++17 single-thread solver and zero-shared-code exact integer Python verifier for the **3D Single Container Loading Problem (3D-CLP)** under **C1 orientation constraints** and **100% bottom-face full vertical support** on the Bischoff & Ratcliff (1995) `BR1–BR7`, Davies & Bischoff (1999) `BR0`, `BR8–BR15` (`587 × 233 × 220`), and fresh **Off-`BR` / `EUR-Pallet` (`1200 × 800 × 1800` mm)** benchmarks.

> **Release `v1.0.0` (2026-12-12 — Complete Reproducible Evidence Bundle):** Bundles frozen `clp_neon_ab.cpp`, 1-line horizon-scaled `clp_neon_ab_scaled.cpp`, cleanroom exact integer verifier `verify/verify_sol_cleanroom.py`, strict archive-bijection verifier `verify_evidence.py`, external GPLv3 comparator reproduction patch & build instructions (`comparator/`), and **all `4,290 / 4,290` triple-verified `.sol` certificates** (`3,200` Full-1600 equal-`30s` `BR0–BR15` + `90` Pilot-`150s` 3-arm unseen + `300` strictly isolated Studio `150/150` clean `150s` unseen confirmatory + `700` Off-`BR` & `EUR-Pallet` generalization exam). Published by **Ainders** (`ainders.dk`).

---

## 1. Method Overview

`clp_neon_ab` is a standalone pure-C++17 single-thread solver (zero external libraries) unifying a structural constructive engine (Phase 1) with gravity-consistent box-level Adaptive Large Neighborhood Search and exact residual-cavity Branch-and-Bound (Phase 2):

1. **Phase 1 — FS-Deck GPB & Elite-Path Dual-Shadow-Price BSG:**
   - **Ceiling-Targeted FS-Deck GPB Block Library:** Generates homogeneous and composite General Packing Blocks (GPBs) using exact-height-bucketed flush X/Y joins and algebraically sound Z-stacking (`b.dx <= a.ax && b.dy <= a.ay`), preserving exact top-face support rectangles at every level.
   - **Floor-Preferring Structural VCS Evaluator:** Uses floor-preferring Manhattan corner ordering (`{mdist, dz_d, -vol}`), ceiling-closure and deck-preserving near-contact scoring (`CS_p`, `p = 0.04`), theorem-gated exact post-consumption 640-bit 1D knapsack `V_loss`, and in-state last-space scarcity urgency.
   - **Elite-Path Iterative-Widening BSG + Adaptive Dual Shadow-Price Waves:** Runs Wave 0 iterative-widening beam search with zero-rollout-cost elite-path injection, followed by 3 adaptive dual shadow-price waves that up-weight stranded item types from the elite pool. Upon beam exhaustion (common on low-`K` classes such as `BR1`), Phase 1 hands off immediately to Phase 2.
2. **Phase 2 — Gravity-Consistent Box-Level Support-DAG ALNS + Residual-Cavity Exact B&B:**
   - **Exact Support-DAG Closure & Space Reconstruction:** Computes individual-box support dependencies (`close_support_dag`) so every destroy operator removes upward-dependent boxes without breaking 100% support, then reconstructs exact Z-plane coplanar-bridged maximal empty spaces (`rebuild_exact_spaces_from_boxes`).
   - **6 Gravity-Consistent Destroy Operators (Adaptive Roulette Weights):** `D1_ceil_headspace`, `D2_void_cavity`, `D3_x_slice_shift` (with rigid compaction and optional X-mirroring), `D4_y_slice_shift` (with rigid compaction and optional Y-mirroring), `D5_z_deck_peel`, and `D6_lowdens_tower`.
   - **Hybrid Cavity Repair + Exact Residual-Cavity B&B:** Rebuilds cavity-fit-filtered residual GPBs targeting open cavity heights, runs dual-pass Elite-Path BSG repair, and invokes exact DFS Branch-and-Bound (`ExactBnBSolver`) on tractable cavities (`removed <= 26`) seeded with the global incumbent lower bound.
   - **Embedded Exact Verifier Guard:** Every candidate accepted into the global incumbent, elite pool, or LNS state passes an internal exact integer 2D slab-sweep full-support check (`verify_packing_exact`).
3. **Time-Horizon Scaling (`src/clp_neon_ab_scaled.cpp`):**
   - Frozen `src/clp_neon_ab.cpp` caps Phase 1 at `10.5s` (`K <= 5`) or `17.0s` (`K > 5`) for the 30s (`28.0s` native) exam.
   - `src/clp_neon_ab_scaled.cpp` adds a single line (`else if (time_limit > 28.0) p1_target *= (time_limit / 28.0);`, line 3375) so Phase 1 scales proportionally at longer horizons (e.g., `150s`), while remaining behaviorally identical to `clp_neon_ab.cpp` for `--time <= 28.0`.

---

## 2. Explicit Disclosure of `K`-Regime Thresholds

To maintain full methodological transparency (per Strategy Room #54 review), we explicitly document every branch in `src/clp_neon_ab.cpp` / `src/clp_neon_ab_scaled.cpp` that depends on the number of distinct box types `K = inst.items.size()`:

| Threshold | Source Lines (`clp_neon_ab.cpp`) | Behavior Controlled | Corresponding `BR` Classes |
|---|---|---|---|
| `K <= 5` | `1062–1063`, `3323`, `3373–3375`, `3446`, `3463`, `3471` | Phase-1 budget share (`10.5s` / `37.5%` vs `17.0s` / `60.7%`), Wave-0 share (`0.52` vs `0.59`), homogeneous GPB share (`60%`, cap `5,500` vs `50%`), Wave 1/3 corner rule (`space_rule = 2` 4-corner vs `0` floor-preferring Manhattan), Wave-3 near-height X/Y joins (`near_xy = true`) | `BR0–BR2` (`K ∈ {1, 3, 5}`) |
| `K <= 10` | `2249` | Blends count-stranded pressure with volume-share pressure (`0.40 * cfrac + 0.60 * min(1.0, 2.2 * vfrac)`) in dual shadow-price updates so single stranded large boxes are priced by volume | `BR0–BR4` (`K ≤ 10`) |
| `K <= 12` | `1063` | Homogeneous GPB budget cap (`4,500` for `6 <= K <= 12` vs `3,200` for `K > 12`) | `BR0–BR5` (`K ≤ 12`) |
| `K <= 15` | `2654`, `3041` | Phase-2 ALNS destroy fractions (`[0.12, 0.76]` / strong kick `[0.28, 0.85]` vs `[0.08, 0.65]` / `[0.20, 0.78]`), mode-0 cavity GPB fill/area thresholds (`0.998`/`0.95` vs `0.980`/`0.90`), and repair beam width/branching (`bw ∈ [28, 72], brf = 10` vs `bw ∈ [16, 44], brf = 8`) | `BR0–BR6` (`K ≤ 15`) |
| `K >= 30` | `3462` | Wave-3 relaxed GPB minimum fill (`0.968` vs `0.975`) for strongly heterogeneous instances | `BR8–BR15` (`K ≥ 30`) |

> **Disclosure Note:** Because these thresholds align with `BR` class boundaries (`K ∈ {5, 10, 12, 15, 30}`), they function as heterogeneity-regime profiles rather than a single regime-free parameter tuple. All thresholds are determined solely from `inst.items.size()` read from the instance file (zero class-name parsing or instance-ID lookups).

---

## 3. Equal-150s Unseen Evaluation: 3-Arm Pilot (`n = 30`) & Strictly Isolated Confirmatory (`n = 150`)

### 3.A Pre-Registered 150s 3-Arm Arm-Selection Pilot (`30` Unseen Triples = `90 / 90` Certificates)

Before scaling to `150s`, we executed a pre-registered 3-arm paired pilot on **30 strictly unseen instances** (`#6` and `#56` in each class `BR1–BR15`; `0` overlap with development `screen20` or the strided-160 exam), using single-thread balanced 6-permutation crossover ordering on `AMD EPYC 7B12` (`Linux 6.6.159+`, `glibc 2.39`).
All **90 / 90** `.sol` certificates passed independent exact integer cleanroom replay (`verify_sol_cleanroom.py`, `tarball_sha256: 6eaadb325dfdc082...`), with **0 / 30** timing-contaminated instances (`mean core_share = 0.9993`, `max steal = 0.0711%`).

- **Comparator:** Same-VM patched `rilianx/Metasolver` (`BSG_CLP --fsb`, native `150s`, mean wall `151.502s`) — the **strongest comparable baseline identified among the inspected results** *(Hajlaoui et al. 2022/2023 paywalled tables unread; see [`SOTA_AUDIT.md`](SOTA_AUDIT.md))*.
- **Bundled Artifacts:** [`results/pilot_150s_30unseen/results_pilot150.json`](results/pilot_150s_30unseen/results_pilot150.json) and [`results/pilot_150s_30unseen/sols_pilot150.tar.gz`](results/pilot_150s_30unseen/sols_pilot150.tar.gz).
- **Our Arms:** Frozen `ab_as_is` (`clp_neon_ab.cpp`, native `148.0s`, mean wall `147.888s`) and 1-line scaled `ab_scaled` (`clp_neon_ab_scaled.cpp`, native `148.0s`, mean wall `147.886s`).

### 3.1 Headline Paired Contrasts (`n = 30`, two-sided 95% Student-$t$ CI, `df = 29`, `t = 2.0452`)

| Contrast | `n` | Mean $\Delta$ (pp) | 95% Paired CI (pp) | W / T / L | Pre-Registered Gate (`>= +0.30 pp`, CI `> 0`) |
|---|---:|---:|:---:|:---:|---|
| **`ab_scaled − Meta` (same-VM)** | 30 | **`+0.7361`** | **`[+0.5339, +0.9383]`** | **`27 / 0 / 3`** | **PASS** |
| **`ab_as_is − Meta` (same-VM)** | 30 | `+0.5054` | `[+0.3200, +0.6909]` | `25 / 0 / 5` | **PASS** |
| **`ab_scaled − ab_as_is`** | 30 | `+0.2307` | `[+0.0324, +0.4290]` | `18 / 1 / 11` | Significant scaling gain (freezes `ab_scaled` for `> 28s`) |
| `ab_scaled − Pub VCS-150s` | 30 | `+0.4996` | `[+0.2710, +0.7282]` | `24 / 0 / 6` | Literature reference (Araya et al. 2017) |
| `ab_as_is − Pub VCS-150s` | 30 | `+0.2689` | `[+0.0178, +0.5200]` | `21 / 0 / 9` | Literature reference (Araya et al. 2017) |
| `Meta − Pub VCS-150s` | 30 | `-0.2365` | `[-0.4697, -0.0033]` | `9 / 0 / 21` | Same-VM calibration offset vs 2017 Xeon |

### 3.2 Regime Breakdown (`150s` Pilot)

| Regime | `n` | `ab_as_is` | **`ab_scaled`** | Same-VM `Meta` | Pub `VCS-150s` | **`ab_scaled − Meta` (95% CI)** | `ab_scaled − ab_as_is` (95% CI) |
|---|---:|---:|---:|---:|---:|---:|---:|
| **Overall (`BR1–15` Unseen)** | 30 | 94.168% | **94.398%** | 93.662% | 93.899% | **+0.736 [+0.534, +0.938]** | +0.231 [+0.032, +0.429] |
| Weakly Het. (`BR1–7`) | 14 | 96.327% | **96.428%** | 95.884% | 96.246% | +0.544 [+0.251, +0.837] | +0.101 [-0.092, +0.294] |
| Strongly Het. (`BR8–15`) | 16 | 92.278% | **92.623%** | 91.718% | 91.844% | **+0.905 [+0.623, +1.186]** | +0.344 [-0.001, +0.689] |
| Low-`K` (`BR1–2`, `K <= 5`) | 4 | 96.979% | 96.884% | 96.687% | 96.707% | +0.197 [-0.780, +1.173] | -0.095 [-0.278, +0.089] |
| High-`K` (`BR3–15`, `K > 5`) | 26 | 93.735% | **94.016%** | 93.197% | 93.467% | **+0.819 [+0.621, +1.018]** | +0.281 [+0.057, +0.504] |


### 3.B Strictly Isolated 150s Unseen Confirmatory Benchmark (`150 / 150` Clean Pairs = `300 / 300` Triple-Verified Certificates)

Following arm freeze (`clp_neon_ab_scaled`), we executed a strictly isolated single-core `150s` paired confirmatory benchmark on `mac-studio-arm64` (`ProcessType=Interactive`, `nice=0`, `taskpolicy -B`, balanced `75/75` `AB->Meta` vs `Meta->AB` crossover: `AB->Meta` `+0.7502 pp`, `Meta->AB` `+0.7265 pp`) across **150 strictly unseen instances** (`10` per class across `BR1–BR15 × {2, 7, 12, 27, 32, 52, 57, 62, 77, 82}`; `0` calibration instances `inst_id % 10 == 1`, `0` overlap with Pilot-150s `{6, 56}`):

- **Strict Timing Isolation:** **`150 / 150` clean pairs, `0 / 150` contaminated** (`min_core_share = 0.9736`, `mean_core_share = 0.9987` across all `300` runs; all `300 / 300` certificates pass all 3 independent cleanroom verifiers).
- **Strong Comparator Above Published `VCS-150s`:** On this clean isolated host, **both** arms beat Araya et al. (2017)'s published `BSG-VCS (150s)` table (`93.4419%`): patched `Metasolver` achieves **`93.6339%` (`+0.1920 pp`, 95% Student-$t_{149}$ CI `[+0.1068, +0.2772]`, `95W / 0T / 55L`)**, confirming the comparator is at full strength rather than degraded, while `clp_neon_ab_scaled` achieves **`94.3723%` (`+0.9304 pp` above published `VCS-150s`, 95% CI `[+0.8271, +1.0337]`, `145W / 0T / 5L`)**.
- **Exact Repeat-Reproducibility Audit (`15 / 15` Instances, `BR1–BR15 #2`):** Re-running `Metasolver` under strict 1-core isolation reproduced **exact byte-for-byte `.sol` SHA-256 hashes (`0.0000 pp` delta) on `13 / 15` instances** (`BR3#2–BR15#2`). The two non-identical repeats (`BR1#2`, `BR2#2`, where wall-clock timer cutoffs advanced slightly at `core_share = 0.9998` vs `0.9873–0.9880`) scored slightly higher while `clp_neon_ab_scaled` still posted **`14W / 0T / 1L`** before and after the repeat (`BR13 #2` is `-0.2156 pp` on both runs, `92.3281%` vs `92.5436%`; zero sign flips; mean repeat shift `+0.0690 pp`). Retaining the first clean run avoids post-hoc selection (`results/studio_150s_150unseen_clean/SUMMARY_studio_meta_repeat_audit.md`).
- **Bundled Artifacts:** [`results/studio_150s_150unseen_clean/results_studio_150s_150unseen_clean.json`](results/studio_150s_150unseen_clean/results_studio_150s_150unseen_clean.json), [`results/studio_150s_150unseen_clean/SUMMARY_studio_150s_150unseen_clean.md`](results/studio_150s_150unseen_clean/SUMMARY_studio_150s_150unseen_clean.md), and [`results/studio_150s_150unseen_clean/sols_studio_150s_150unseen_clean.tar.gz`](results/studio_150s_150unseen_clean/sols_studio_150s_150unseen_clean.tar.gz).

| Confirmatory Regime (`150s`, Clean Isolated) | `n` | **`clp_neon_ab_scaled`** | Same-Host `Meta` | Pub `VCS-150s` | **`AB − Meta` (pp, 95% $t$-CI)** | **`AB − Pub150` (pp, 95% $t$-CI)** | `Meta − Pub150` (pp, 95% $t$-CI) | W / T / L vs Meta |
|---|---:|---:|---:|---:|---:|---:|---:|:---:|
| **All Unseen (`BR1–15`)** | 150 | **94.3723%** | 93.6339% | 93.4419% | **+0.7384** `[+0.6586, +0.8182]` | **+0.9304** `[+0.8271, +1.0337]` | +0.1920 `[+0.1068, +0.2772]` | **142 / 1 / 7** |
| Weakly Het. (`BR1–7`) | 70 | **95.9899%** | 95.4693% | 95.4691% | **+0.5206** `[+0.4272, +0.6141]` | **+0.5208** `[+0.4145, +0.6271]` | +0.0001 `[-0.1001, +0.1004]` | 63 / 1 / 6 |
| Strongly Het. (`BR8–15`) | 80 | **92.9568%** | 92.0279% | 91.6680% | **+0.9289** `[+0.8181, +1.0398]` | **+1.2888** `[+1.1629, +1.4147]` | +0.3599 `[+0.2358, +0.4840]` | **79 / 0 / 1** |

---

## 4. Full 1,600-Instance Equal-30s Paired Benchmark (`BR0–BR15`)

<!-- POPULATE_FROM_RESULTS_1600 -->
- **Run Provenance:** `mode=paired` | equal budget `30s` | coverage `1600/1600` (`missing=0`, `duplicates=0`, `complete_1600=True`) | merged `2026-12-09T15:16:55Z`
- **1-to-1 Certificate Bijection Audit (`verify_sol_cleanroom.py`):** **`3200 / 3200` PASS** (`all_ok=True`, `missing=0`, `extra=0`, `errors=0`)
- **Timing Hygiene (`core_share >= 0.95`, `steal_pct <= 2.0%`):** `clp_neon_ab` contaminated `13/1600` (mean wall `27.883s`, mean core `0.9953`, max steal `2.938%`) | `Metasolver` contaminated `11/1600` (mean wall `31.069s`, mean core `0.9951`, max steal `3.256%`)
- **Full Tables & Checksum Manifest:** See [`results/RESULTS_1600.md`](results/RESULTS_1600.md) and [`results/MANIFEST_1600.json`](results/MANIFEST_1600.json).

### 4.1 Pre-Registered Primary Unseen Holdouts (Exact 95% Paired Student-$t$ CIs)

> **Primary Timing-Clean Holdouts (`core_share >= 0.95`, `steal_pct <= 2.0%` on both arms; `clp_neon_ab` native `28.0s` / mean wall `27.883s` vs `Metasolver` native `30s` / mean wall `31.069s`):**
> - **Clean Unseen `BR1–15` (`n = 1,337`):** **`+0.7254 pp`** (`95% CI [+0.6937, +0.7571]`, **`1,193W / 20T / 124L`**)
> - **Clean Unseen `BR0–15` (`n = 1,427`):** **`+0.7198 pp`** (`95% CI [+0.6845, +0.7551]`, **`1,229W / 73T / 125L`**)
>
> Full unseen cohorts (descriptive, including the 13 contaminated pairs) are reported below for complete transparency:

| Holdout Regime | Role | `n` | **`clp_neon_ab`** | Same-VM `Meta` | Pub `VCS-30s` | Pub `VCS-150s` | **`AB − Meta` (pp, 95% CI)** | `AB − Pub30` (pp, 95% CI) | `AB − Pub150` (pp, 95% CI) | W / T / L vs Meta |
|---|---|---:|---:|---:|---:|---:|---:|---:|---:|:---:|
| `UNSEEN_1350_BR1_15` (`inst % 10 != 1`, full cohort) | Descriptive (30s) | 1350 | **93.4843%** | 92.7564% | 92.9209% | 93.3669% | **+0.7279** [+0.6964, +0.7593] | +0.5635 [+0.5291, +0.5978] | +0.1175 [+0.0878, +0.1471] | 1206 / 20 / 124 |
| `UNSEEN_1440_BR0_15` (`inst % 10 != 1`, full cohort) | Descriptive (30s) | 1440 | **93.3066%** | 92.5845% | 92.7426% | 93.1622% | **+0.7221** [+0.6871, +0.7572] | +0.5639 [+0.5268, +0.6011] | +0.1444 [+0.1106, +0.1782] | 1242 / 73 / 125 |
| `UNSEEN_1320_NOPILOT_BR1_15` (excl. `#6,#56`) | Pilot-Excluded | 1320 | **93.4754%** | 92.7495% | 92.9104% | 93.3548% | **+0.7259** [+0.6940, +0.7578] | +0.5650 [+0.5304, +0.5996] | +0.1206 [+0.0908, +0.1505] | 1177 / 20 / 123 |
| `UNSEEN_1410_NOPILOT_BR0_15` (excl. `#6,#56`) | Pilot-Excluded | 1410 | **93.2945%** | 92.5743% | 92.7290% | 93.1465% | **+0.7202** [+0.6846, +0.7558] | +0.5654 [+0.5279, +0.6029] | +0.1479 [+0.1137, +0.1821] | 1213 / 73 / 124 |

### 4.2 Full Benchmark Regimes & Clean-Only Sensitivity (`BR0–BR15`)

| Regime | `n` | **`clp_neon_ab`** | Same-VM `Meta` | Pub `VCS-30s` | Pub `VCS-150s` | **`AB − Meta` (pp, 95% CI)** | `AB − Pub30` (pp) | `AB − Pub150` (pp) | W / T / L | Clean-Only `AB − Meta` (`n`) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|:---:|---:|
| **`BR1–15` (Full 1,500 Standard)** | 1500 | **93.4814%** | 92.7550% | 92.9185% | 93.3686% | **+0.7264** [+0.6962, +0.7566] | +0.5629 | +0.1128 | 1341 / 20 / 139 | +0.7233 (`1485`) |
| **`BR0–15` (All 1,600)** | 1600 | **93.2972%** | 92.5767% | 92.7359% | 93.1591% | **+0.7205** [+0.6871, +0.7538] | +0.5612 | +0.1381 | 1380 / 80 / 140 | +0.7175 (`1585`) |
| `BR1–7` (Weakly Het., 700) | 700 | **95.2726%** | 94.6836% | 94.9546% | 95.2113% | **+0.5891** [+0.5511, +0.6270] | +0.3180 | +0.0613 | 610 / 20 / 70 | +0.5885 (`698`) |
| `BR8–15` (Strongly Het., 800) | 800 | **91.9141%** | 91.0675% | 91.1370% | 91.7562% | **+0.8466** [+0.8023, +0.8909] | +0.7771 | +0.1579 | 731 / 0 / 69 | +0.8428 (`787`) |
| `BR0` (Homogeneous, 100) | 100 | **90.5338%** | 89.9026% | 89.9969% | 90.0175% | **+0.6312** [+0.3464, +0.9159] | +0.5369 | +0.5163 | 39 / 60 / 1 | +0.6312 (`100`) |

### 4.3 Class-by-Class Results (`BR0–BR15`)

| Class | `n` | **`clp_neon_ab`** | Same-VM `Meta` | Pub `VCS-30s` | Pub `VCS-150s` | `AB − Meta` (pp) | `AB − Pub30` (pp) | `AB − Pub150` (pp) | W / T / L | Verified (AB/Meta) |
|---|---:|---:|---:|---:|---:|---:|---:|---:|:---:|:---:|
| `BR0` | 100 | **90.5338%** | 89.9026% | 89.9969% | 90.0175% | +0.6312 | +0.5369 | +0.5163 | 39 / 60 / 1 | 100/100 |
| `BR1` | 100 | **94.8930%** | 94.5135% | 94.5833% | 94.7442% | +0.3795 | +0.3097 | +0.1488 | 76 / 12 / 12 | 100/100 |
| `BR2` | 100 | **95.3386%** | 94.8627% | 95.1981% | 95.3807% | +0.4759 | +0.1405 | -0.0421 | 78 / 5 / 17 | 100/100 |
| `BR3` | 100 | **95.7067%** | 95.1485% | 95.3833% | 95.6538% | +0.5582 | +0.3234 | +0.0529 | 87 / 2 / 11 | 100/100 |
| `BR4` | 100 | **95.4807%** | 94.9149% | 95.2183% | 95.4837% | +0.5658 | +0.2624 | -0.0030 | 87 / 0 / 13 | 100/100 |
| `BR5` | 100 | **95.4160%** | 94.7170% | 95.0762% | 95.3262% | +0.6990 | +0.3398 | +0.0898 | 94 / 0 / 6 | 100/100 |
| `BR6` | 100 | **95.2606%** | 94.5997% | 94.8856% | 95.2281% | +0.6609 | +0.3750 | +0.0325 | 91 / 1 / 8 | 100/100 |
| `BR7` | 100 | **94.8128%** | 94.0289% | 94.3375% | 94.6625% | +0.7840 | +0.4753 | +0.1503 | 97 / 0 / 3 | 100/100 |
| `BR8` | 100 | **94.0833%** | 93.2157% | 93.2910% | 93.7297% | +0.8676 | +0.7923 | +0.3536 | 92 / 0 / 8 | 100/100 |
| `BR9` | 100 | **93.3536%** | 92.6180% | 92.6727% | 93.2126% | +0.7355 | +0.6809 | +0.1410 | 92 / 0 / 8 | 100/100 |
| `BR10` | 100 | **92.8859%** | 92.1258% | 92.1103% | 92.6506% | +0.7601 | +0.7756 | +0.2353 | 88 / 0 / 12 | 100/100 |
| `BR11` | 100 | **92.1659%** | 91.3614% | 91.4445% | 91.9618% | +0.8045 | +0.7214 | +0.2041 | 96 / 0 / 4 | 100/100 |
| `BR12` | 100 | **91.6607%** | 90.7179% | 90.7378% | 91.3468% | +0.9428 | +0.9229 | +0.3139 | 91 / 0 / 9 | 100/100 |
| `BR13` | 100 | **90.9610%** | 90.2611% | 90.2584% | 90.9222% | +0.6999 | +0.7026 | +0.0388 | 89 / 0 / 11 | 100/100 |
| `BR14` | 100 | **90.4094%** | 89.4718% | 89.6296% | 90.3951% | +0.9376 | +0.7798 | +0.0143 | 89 / 0 / 11 | 100/100 |
| `BR15` | 100 | **89.7930%** | 88.7683% | 88.9516% | 89.8306% | +1.0247 | +0.8414 | -0.0376 | 94 / 0 / 6 | 100/100 |
<!-- /POPULATE_FROM_RESULTS_1600 -->

---

## 5. Off-`BR` `K`-Gap & `EUR-Pallet` (`1200 × 800 × 1800` mm) Generalization Exam (`350 / 350` Pairs = `700 / 700` Triple-Verified Certificates)

To test directly against the objection that the `K`-regime thresholds in Section 2 (`K ∈ {5, 10, 12, 15, 30}`) or geometric parameters are overfitted to the 16 canonical `BR` classes or the `587 × 233 × 220` shipping container, we generated **350 fresh deterministic instances** (`master_seed = 20261209`, `25` instances per cell, balanced `175/175` execution order, `0 / 350` timing-contaminated) spanning **every intermediate off-`BR` box-type count `K ∈ {4, 7, 11, 13, 17, 25, 35}`** across two container geometries:
1. **`OFFBR` (`587 × 233 × 220`, `n = 175`):** Standard `BR` container dimensions at strictly non-`BR` heterogeneity counts `K`.
2. **`EURPAL` (`1200 × 800 × 1800` mm, `n = 175`):** Standard retail/warehouse **EUR pallet** footprint and height with proportionally scaled retail carton dimensions (`115–465 × 95–385 × 75–310` mm, C1 stability rule `d_i <= 2 * dz`).

Frozen `clp_neon_ab` (`30s`, zero retuning) wins **every single `(Container, K)` cell (`14 / 14` positive with 95% CI strictly `> 0`)**, achieving **`+0.6226 pp` (`[+0.5395, +0.7057]`, `153W / 5T / 17L`) on `OFFBR`** and an even larger **`+1.0678 pp` (`[+0.9335, +1.2020]`, `159W / 5T / 11L`) on `EURPAL`**, for an overall **`+0.8452 pp` (`[+0.7632, +0.9272]`, `312W / 10T / 28L`) across all `350` fresh pairs** (`700 / 700` certificates triple-verified). All instance files, generator script, JSON results, and `.sol` tarballs are self-contained under [`results/off_br_pallet_exam/`](results/off_br_pallet_exam/).

| Cell | Container Geometry | `K` (Off-`BR`) | `n` | **`clp_neon_ab − Meta` (pp)** | 95% Paired CI (pp) | W / T / L | Triple-Verified (`AB/Meta`) | Contam |
|---|---|---:|---:|---:|:---:|:---:|:---:|---:|
| `OFFBR_K4` | `587 × 233 × 220` | 4 | 25 | **`+0.3046`** | `[+0.1376, +0.4715]` | 19 / 4 / 2 | 25 / 25 | 0 |
| `OFFBR_K7` | `587 × 233 × 220` | 7 | 25 | **`+0.5179`** | `[+0.3023, +0.7336]` | 22 / 1 / 2 | 25 / 25 | 0 |
| `OFFBR_K11` | `587 × 233 × 220` | 11 | 25 | **`+0.5954`** | `[+0.3800, +0.8108]` | 22 / 0 / 3 | 25 / 25 | 0 |
| `OFFBR_K13` | `587 × 233 × 220` | 13 | 25 | **`+0.6305`** | `[+0.4716, +0.7893]` | 24 / 0 / 1 | 25 / 25 | 0 |
| `OFFBR_K17` | `587 × 233 × 220` | 17 | 25 | **`+0.6843`** | `[+0.4305, +0.9380]` | 22 / 0 / 3 | 25 / 25 | 0 |
| `OFFBR_K25` | `587 × 233 × 220` | 25 | 25 | **`+0.8754`** | `[+0.5898, +1.1611]` | 22 / 0 / 3 | 25 / 25 | 0 |
| `OFFBR_K35` | `587 × 233 × 220` | 35 | 25 | **`+0.7504`** | `[+0.5131, +0.9877]` | 22 / 0 / 3 | 25 / 25 | 0 |
| **`OFFBR` Aggregate** | **`587 × 233 × 220`** | **`4..35`** | **175** | **`+0.6226`** | **`[+0.5395, +0.7057]`** | **153 / 5 / 17** | **175 / 175** | **0** |
| `EURPAL_K4` | `1200 × 800 × 1800` mm | 4 | 25 | **`+0.5413`** | `[+0.2745, +0.8080]` | 20 / 3 / 2 | 25 / 25 | 0 |
| `EURPAL_K7` | `1200 × 800 × 1800` mm | 7 | 25 | **`+0.7534`** | `[+0.4593, +1.0475]` | 23 / 1 / 1 | 25 / 25 | 0 |
| `EURPAL_K11` | `1200 × 800 × 1800` mm | 11 | 25 | **`+1.2289`** | `[+0.8070, +1.6509]` | 22 / 1 / 2 | 25 / 25 | 0 |
| `EURPAL_K13` | `1200 × 800 × 1800` mm | 13 | 25 | **`+0.8889`** | `[+0.6230, +1.1548]` | 24 / 0 / 1 | 25 / 25 | 0 |
| `EURPAL_K17` | `1200 × 800 × 1800` mm | 17 | 25 | **`+1.1178`** | `[+0.7974, +1.4383]` | 23 / 0 / 2 | 25 / 25 | 0 |
| `EURPAL_K25` | `1200 × 800 × 1800` mm | 25 | 25 | **`+1.4629`** | `[+1.0751, +1.8507]` | 23 / 0 / 2 | 25 / 25 | 0 |
| `EURPAL_K35` | `1200 × 800 × 1800` mm | 35 | 25 | **`+1.4813`** | `[+1.0287, +1.9339]` | 24 / 0 / 1 | 25 / 25 | 0 |
| **`EURPAL` Aggregate** | **`1200 × 800 × 1800` mm** | **`4..35`** | **175** | **`+1.0678`** | **`[+0.9335, +1.2020]`** | **159 / 5 / 11** | **175 / 175** | **0** |
| **Combined `OFFBR + EURPAL`** | **Both Geometries** | **`4..35`** | **350** | **`+0.8452`** | **`[+0.7632, +0.9272]`** | **312 / 10 / 28** | **350 / 350** | **0** |

---

## 6. Independent Cleanroom Verification & Reproducibility

Run the full local self-verification suite (frozen SHA-256 checks, standalone C++17 `-O3 -Wall -Wextra` builds, `verify_sol_cleanroom.py --self-test` covering `3/3` positive + `10/10` negative tamper controls, bundled `4,290`-certificate replay via `verify_evidence.py`, and full `SHA256SUMS.txt` verification):

```bash
./verify_all.sh
```

### Manual Compilation, Single-Instance Execution & Full 4,290-Certificate Replay

```bash
# Compile frozen 30s solver (or clp_neon_ab_scaled.cpp for > 28s horizons)
mkdir -p build
c++ -O3 -std=c++17 -Wall -Wextra src/clp_neon_ab.cpp -o build/clp_neon_ab
c++ -O3 -std=c++17 -Wall -Wextra src/clp_neon_ab_scaled.cpp -o build/clp_neon_ab_scaled

# Solve a single Bischoff & Ratcliff instance (28.0s native budget for 30s wall exam)
./build/clp_neon_ab --instance-file /path/to/BR10.txt --inst-index 6 --time 28.0 --out BR10_6.sol

# Independently verify a single .sol certificate (zero shared code, exact integer arithmetic)
python3 verify/verify_sol_cleanroom.py --br-file /path/to/BR10.txt --inst 6 --sol BR10_6.sol

# Replay strict 1-to-1 bijection check across bundled Full-1600 results JSON and 16 class .sol tarballs (3,200 sols)
python3 verify/verify_sol_cleanroom.py --br-dir /path/to/BR --verify-bijection results/results_1600_merged.json results/sols_full1600_30s/sols_BR*.tar.gz

# Replay all 4,290 bundled certificates (Full-1600 + Pilot-150s + Studio-150 Clean 150s + Off-BR/EUR-Pallet 350-pair)
# (To rebuild the external GPLv3 Metasolver comparator from commit 79c8e67 + patch, see comparator/README.md)
python3 verify_evidence.py --br-dir /path/to/BR
```

---

## 7. Comparator Framing, Provenance & Limitations

- **Published SOTA Positioning:** Based on our primary-source 2017–2026 audit ([`SOTA_AUDIT.md`](SOTA_AUDIT.md)), **Araya, Guerrero & Nuñez (COR 2017) `BSG-VCS` (`--fsb`)** is the **strongest comparable baseline identified among the inspected results** on `BR0–BR15`. Both Guesser et al. (EJOR 2026) and Quan et al. (GECCO 2026) are verified directly from source code to omit a vertical-support constraint (minimum required support `0%`, allowing ceiling-anchored placements). Hajlaoui et al. (Eng. Optim. 2022/2023) studies full support via deep RL; Unpaywall and OpenAlex list no open copy (`PAYWALLED / UNREAD`, numeric tables and publisher-linked Figshare dataset unverified here), and its verbatim OpenAlex abstract reports homogeneous-box benchmark tests, heterogeneous generalization, and a remaining optimality gap relative to OR heuristics.
- **Artifact Lineage (`v1.0.0` Naming Clarity):** The earlier 5 Dec 2026 multi-start best-known dataset (`release_v1_0_0/` / `ainders-3dclp-full-support-v1.0.0`, held in `#1782`) is explicitly marked **`SUPERSEDED`** (`SUPERSEDED.md`) so only this clean-room solver + equal-budget paired evidence package (`ainders-3dclp-fs-alns` `v1.0.0`) carries active `v1.0.0` release candidacy.
- **Host & Hardware Sensitivity:** Because wall-clock search budgets (`28s` / `148s`) and LNS/B&B iteration windows (`420–1250 ms`) are time-bounded, absolute utilization varies slightly across CPUs (e.g., Apple Silicon vs cloud `AMD EPYC 7B12`). Primary claims therefore rely on **same-VM / same-host paired comparisons** with alternating execution order and CPU steal/core-share telemetry, rather than cross-hardware comparisons against 2017 tables alone.
- **Clean-Room MIT Provenance:** See [`PROVENANCE.md`](PROVENANCE.md) for full attribution, license boundaries, Astra 6.2's zero-42-token-match clean-room audit against 65 GPLv3 `Metasolver` files, and reproducible external comparator build instructions (`comparator/README.md` & `comparator/public-metasolver-fsb-v1.0.0.patch` against `rilianx/Metasolver` commit `79c8e67ee16e960aaeaa8606667ffa92ac709a55`, open upstream issue [`rilianx/Metasolver#5`](https://github.com/rilianx/Metasolver/issues/5)).
- **Citation:** See [`CITATION.cff`](CITATION.cff) and [`LICENSE`](LICENSE).

## AI-Assisted Research & Verification Disclosure

This work was conducted by **Anders Houlberg** (Research Lead, Ainders Math Lab, Copenhagen, Denmark) using Ainders Math Lab's AI-assisted mathematical research and formal-verification workflow, covering literature analysis, search-heuristic engineering, formalization, code synthesis, and independent multi-model adversarial review. Every mathematical claim and certificate in this repository is independently machine-checked by formal proof kernels and/or deterministic external verifiers, and the human author takes full responsibility for the release.
