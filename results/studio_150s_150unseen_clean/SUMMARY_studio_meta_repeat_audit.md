# Studio `Meta_patched` Exact Repeat-Reproducibility Audit (Fable #2131 Cleanliness Test)

- **Status:** `COMPLETE` (`15/15` completed, updated `2026-12-09T18:40:40Z`)
- **Host:** `mac-studio-arm64` (strict 1-core isolation, `nice=0`, `taskpolicy -B`)
- **Binary:** `BSG_CLP_patched` (`ad33cf689ac6...`)
- **Exact utilization match:** **`13/15`** (mean delta `0.069031` pp, max |delta| `0.65289` pp)
- **Exact `.sol` SHA-256 match:** **`13/15`**
- **Timing clean (`core_share >= 0.95`):** `15/15` | **Triple-verified:** `15/15`

| Instance | Ref Source | Ref Util % | Repeat Util % | Delta (pp) | Util Match | SHA Match | Core Share | 3-Verifier |
|---|---|---:|---:|---:|---|---|---:|---|
| BR1#2 | rerun_18 | 95.5338 | 95.9164 | +0.3826 | NO | NO | 0.9998 | PASS |
| BR2#2 | rerun_18 | 95.1692 | 95.8221 | +0.6529 | NO | NO | 0.9998 | PASS |
| BR3#2 | rerun_18 | 95.5927 | 95.5927 | +0.0000 | YES | YES | 0.9995 | PASS |
| BR4#2 | rerun_18 | 95.8126 | 95.8126 | +0.0000 | YES | YES | 0.9998 | PASS |
| BR5#2 | rerun_29 | 95.8339 | 95.8339 | +0.0000 | YES | YES | 0.9999 | PASS |
| BR6#2 | rerun_29 | 95.9309 | 95.9309 | +0.0000 | YES | YES | 0.9998 | PASS |
| BR7#2 | rerun_18 | 95.0283 | 95.0283 | +0.0000 | YES | YES | 0.9996 | PASS |
| BR8#2 | rerun_29 | 94.4974 | 94.4974 | +0.0000 | YES | YES | 0.9998 | PASS |
| BR9#2 | rerun_29 | 94.0777 | 94.0777 | +0.0000 | YES | YES | 0.9996 | PASS |
| BR10#2 | rerun_18 | 93.2539 | 93.2539 | +0.0000 | YES | YES | 0.9996 | PASS |
| BR11#2 | rerun_29 | 93.0656 | 93.0656 | +0.0000 | YES | YES | 0.9998 | PASS |
| BR12#2 | rerun_18 | 91.3344 | 91.3344 | +0.0000 | YES | YES | 0.9998 | PASS |
| BR13#2 | rerun_29 | 92.5436 | 92.5436 | +0.0000 | YES | YES | 0.9996 | PASS |
| BR14#2 | rerun_18 | 91.0397 | 91.0397 | +0.0000 | YES | YES | 0.9996 | PASS |
| BR15#2 | rerun_29 | 90.5742 | 90.5742 | +0.0000 | YES | YES | 0.9996 | PASS |
