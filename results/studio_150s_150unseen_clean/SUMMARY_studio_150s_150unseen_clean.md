# Studio 150s Equal-Budget Confirmatory (150/150 Clean Unseen BR1-15)

- **Generated (UTC):** `2026-12-10T00:27:39Z`
- **Host:** `mac-studio-arm64` (strict single-core isolation, `min_core_share = 0.9736`, `0/150` contaminated)
- **Binaries:** `clp_neon_ab_scaled` (`1b2e0b15c638...`) vs `Meta_patched` (`ad33cf689ac6...`)
- **Unseen Instance IDs (`10` per class across `BR1..BR15`):** `{2, 7, 12, 27, 32, 52, 57, 62, 77, 82}` (strictly disjoint from MacBook `S4+S5` `{17, 22, 67, 72}` and calibration `inst_id % 10 == 1`)
- **Sources:** `studio_90unseen_clean` (90) + `studio_60unseen_s6s7` (60) = **150/150**
- **Verification:** **150/150 pairs (300/300 `.sol` files) PASS all 3 independent verifiers** (`verify_sol_cleanroom`, `verify_3dclp --full-support`, `astra_cleanroom_verify_3dclp`).

## Headline Numbers (Provisional Pending Independent Astra/Fable Audit)
- **All 150 unseen pairs (`BR1-15`):** `AB = 94.3723%` vs `Meta_patched = 93.6339%` -> **`+0.7384 pp`** (95% CI `[+0.6586, +0.8182]`), **`142W / 1T / 7L`**
- **BR1-7 (`n=70`):** `AB = 95.9899%` vs `Meta_patched = 95.4693%` -> **`+0.5206 pp`** (95% CI `[+0.4272, +0.6141]`), **`63W / 1T / 6L`**
- **BR8-15 (`n=80`):** `AB = 92.9568%` vs `Meta_patched = 92.0279%` -> **`+0.9289 pp`** (95% CI `[+0.8181, +1.0398]`), **`79W / 0T / 1L`**

## Newly Completed Slice Pair (`S6+S7`, `n=60`, `{27, 32, 77, 82}`)
- **All 60 pairs (`BR1-15`):** `AB = 94.4029%` vs `Meta_patched = 93.7140%` -> **`+0.6889 pp`** (95% CI `[+0.5638, +0.8140]`), **`55W / 1T / 4L`**, `min_core_share = 0.9995`, `60/60` clean, `60/60` triple-verified.
- **BR1-7 (`n=28`):** **`+0.4911 pp`** (`23W / 1T / 4L`)
- **BR8-15 (`n=32`):** **`+0.8619 pp`** (`32W / 0T / 0L`)
