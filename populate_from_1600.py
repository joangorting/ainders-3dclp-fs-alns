#!/usr/bin/env python3
"""Populate the staged MIT release README & results/ folder from a finished Full-1600 run.

Reads RESULTS_1600.md, results_1600_merged.json, and MANIFEST_1600.json from --run-dir
(read-only — never modifies the source run directory), copies MANIFEST_1600.json and
RESULTS_1600.md into results/, injects exact verified tables between the
<!-- POPULATE_FROM_RESULTS_1600 --> markers in README.md, runs
verify/verify_sol_cleanroom.py --self-test, verifies frozen SHA-256 hashes, and writes
SHA256SUMS.txt for the staged release directory.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import math
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence

STAGE_DIR = Path(__file__).resolve().parent
DEFAULT_RUN_DIR = (
    STAGE_DIR.parent
    / "track_b_neon"
    / "full_1600_colab"
    / "runs"
    / "full1600_30s_paired"
)

START_MARKER = "<!-- POPULATE_FROM_RESULTS_1600 -->"
END_MARKER = "<!-- /POPULATE_FROM_RESULTS_1600 -->"

FROZEN_SHA256: Dict[str, str] = {
    "src/clp_neon_ab.cpp": "5e31cb5227a264faec0445952f48a6bebeb497f915af3fc01df953292245fa39",
    "src/clp_neon_ab_scaled.cpp": "332973cf3a36cd9334e33baf35556a0adcf5684074081635037965d09a4ce642",
    "verify/verify_sol_cleanroom.py": "dde277d7d14e5e6faaf7abba0032cd0c167e3aa81d60066b453488e795f63aa0",
}


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def fmt_pct(v: Any, digits: int = 4) -> str:
    return f"{v:.{digits}f}%" if v is not None else "N/A"


def fmt_pp(v: Any, digits: int = 4) -> str:
    return f"{v:+.{digits}f}" if v is not None else "N/A"


def fmt_ci(ci: Optional[Dict[str, Any]], digits: int = 4) -> str:
    if not ci:
        return "N/A"
    return f"[{ci['lo']:+.{digits}f}, {ci['hi']:+.{digits}f}]"


def fmt_wtl(wtl: Optional[Sequence[int]]) -> str:
    if not wtl or len(wtl) != 3:
        return "—"
    return f"{wtl[0]} / {wtl[1]} / {wtl[2]}"


def render_1600_block(merged: Dict[str, Any], manifest: Dict[str, Any]) -> str:
    cov = merged.get("coverage") or {}
    summary = merged.get("summary") or {}
    bij = merged.get("bijection_audit") or manifest.get("bijection_audit")
    mode = merged.get("mode", "paired")
    tls = merged.get("time_limits_sec") or []
    tl_str = "/".join(f"{t:g}s" for t in tls) if tls else "30s"
    s0 = summary.get("BR0_15") or {}

    lines: List[str] = []
    lines.append(
        f"- **Run Provenance:** `mode={mode}` | equal budget `{tl_str}` | "
        f"coverage `{cov.get('present')}/{cov.get('expected')}` "
        f"(`missing={cov.get('missing')}`, `duplicates={cov.get('duplicates')}`, "
        f"`complete_1600={cov.get('complete_1600')}`) | merged `{merged.get('utc_merged')}`"
    )
    if bij is not None:
        lines.append(
            f"- **1-to-1 Certificate Bijection Audit (`verify_sol_cleanroom.py`):** "
            f"**`{bij.get('verified_bijection_count')} / {bij.get('expected_sol_keys')}` PASS** "
            f"(`all_ok={bij.get('all_ok')}`, `missing={bij.get('missing_in_tarball')}`, "
            f"`extra={bij.get('extra_in_tarball')}`, `errors={bij.get('error_count')}`)"
        )
    if s0:
        contam_line = (
            f"- **Timing Hygiene (`core_share >= 0.95`, `steal_pct <= 2.0%`):** "
            f"`clp_neon_ab` contaminated `{s0.get('contaminated_ab')}/{s0.get('n')}` "
            f"(mean wall `{s0.get('ab_mean_wall_sec', 0.0):.3f}s`, "
            f"mean core `{s0.get('ab_mean_core_share', 0.0):.4f}`, "
            f"max steal `{s0.get('ab_max_steal_pct', 0.0):.3f}%`)"
        )
        if mode == "paired" and s0.get("meta_mean_wall_sec") is not None:
            contam_line += (
                f" | `Metasolver` contaminated `{s0.get('contaminated_meta')}/{s0.get('n')}` "
                f"(mean wall `{s0.get('meta_mean_wall_sec', 0.0):.3f}s`, "
                f"mean core `{s0.get('meta_mean_core_share', 0.0):.4f}`, "
                f"max steal `{s0.get('meta_max_steal_pct', 0.0):.3f}%`)"
            )
        lines.append(contam_line)
    lines.append(
        "- **Full Tables & Checksum Manifest:** See [`results/RESULTS_1600.md`](results/RESULTS_1600.md) "
        "and [`results/MANIFEST_1600.json`](results/MANIFEST_1600.json)."
    )
    lines.append("")

    # Table 4.1: Pre-Registered Unseen Holdouts (Clean-Only Primary, Full Cohorts Descriptive)
    lines.append("### 4.1 Pre-Registered Primary Unseen Holdouts (Exact 95% Paired Student-$t$ CIs)")
    lines.append("")
    instances = merged.get("instances") or []
    cvol_br = 587 * 233 * 220

    def _clean_holdout_wtl(min_class: int) -> Optional[Sequence[int]]:
        if not instances or mode != "paired":
            return None
        w = t = l = 0
        for inst_row in instances:
            if inst_row.get("class", -1) < min_class or inst_row.get("inst_index_1based", 0) % 10 == 1:
                continue
            res = inst_row.get("results") or {}
            ab_r = res.get("clp_neon_ab") or {}
            me_r = res.get("metasolver") or {}
            if ab_r.get("contaminated") or me_r.get("contaminated"):
                continue
            ab_v = ab_r.get("volume")
            me_v = me_r.get("volume")
            if ab_v is None or me_v is None:
                continue
            if ab_v > me_v:
                w += 1
            elif ab_v == me_v:
                t += 1
            else:
                l += 1
        return (w, t, l) if (w + t + l) > 0 else None

    u1350 = summary.get("UNSEEN_1350_BR1_15") or {}
    u1440 = summary.get("UNSEEN_1440_BR0_15") or {}
    if mode == "paired" and u1350.get("clean_paired_n") and u1440.get("clean_paired_n"):
        ab_wall = s0.get("ab_mean_wall_sec", 0.0)
        me_wall = s0.get("meta_mean_wall_sec", 0.0)
        wtl_1337 = _clean_holdout_wtl(1)
        wtl_1427 = _clean_holdout_wtl(0)
        lines.append(
            f"> **Primary Timing-Clean Holdouts (`core_share >= 0.95`, `steal_pct <= 2.0%` on both arms; "
            f"`clp_neon_ab` native `28.0s` / mean wall `{ab_wall:.3f}s` vs `Metasolver` native `30s` / mean wall `{me_wall:.3f}s`):**"
        )
        lines.append(
            f"> - **Clean Unseen `BR1–15` (`n = {u1350['clean_paired_n']:,}`):** "
            f"**`{fmt_pp(u1350.get('clean_ab_minus_meta_pp'))} pp`** "
            f"(`95% CI {fmt_ci(u1350.get('ci95_clean_ab_minus_meta_pp'))}`"
            + (f", **`{wtl_1337[0]:,}W / {wtl_1337[1]}T / {wtl_1337[2]}L`**)" if wtl_1337 else ")")
        )
        lines.append(
            f"> - **Clean Unseen `BR0–15` (`n = {u1440['clean_paired_n']:,}`):** "
            f"**`{fmt_pp(u1440.get('clean_ab_minus_meta_pp'))} pp`** "
            f"(`95% CI {fmt_ci(u1440.get('ci95_clean_ab_minus_meta_pp'))}`"
            + (f", **`{wtl_1427[0]:,}W / {wtl_1427[1]}T / {wtl_1427[2]}L`**)" if wtl_1427 else ")")
        )
        lines.append(">")
        lines.append(
            f"> Full unseen cohorts (descriptive, including the {s0.get('contaminated_ab', 0)} contaminated pairs) "
            "are reported below for complete transparency:"
        )
        lines.append("")

    lines.append(
        "| Holdout Regime | Role | `n` | **`clp_neon_ab`** | Same-VM `Meta` | Pub `VCS-30s` | Pub `VCS-150s` | "
        "**`AB − Meta` (pp, 95% CI)** | `AB − Pub30` (pp, 95% CI) | `AB − Pub150` (pp, 95% CI) | W / T / L vs Meta |"
    )
    lines.append("|---|---|---:|---:|---:|---:|---:|---:|---:|---:|:---:|")
    for label, role, key in [
        ("`UNSEEN_1350_BR1_15` (`inst % 10 != 1`, full cohort)", "Descriptive (30s)", "UNSEEN_1350_BR1_15"),
        ("`UNSEEN_1440_BR0_15` (`inst % 10 != 1`, full cohort)", "Descriptive (30s)", "UNSEEN_1440_BR0_15"),
        ("`UNSEEN_1320_NOPILOT_BR1_15` (excl. `#6,#56`)", "Pilot-Excluded", "UNSEEN_1320_NOPILOT_BR1_15"),
        ("`UNSEEN_1410_NOPILOT_BR0_15` (excl. `#6,#56`)", "Pilot-Excluded", "UNSEEN_1410_NOPILOT_BR0_15"),
    ]:
        row = summary.get(key)
        if not row or row.get("n", 0) == 0:
            continue
        lines.append(
            f"| {label} | {role} | {row['n']} | **{fmt_pct(row.get('ab_mean_pct'))}** | "
            f"{fmt_pct(row.get('meta_mean_pct'))} | {fmt_pct(row.get('pub_vcs30_mean_pct'))} | "
            f"{fmt_pct(row.get('pub_vcs150_mean_pct'))} | "
            f"**{fmt_pp(row.get('ab_minus_meta_pp'))}** {fmt_ci(row.get('ci95_ab_minus_meta_pp'))} | "
            f"{fmt_pp(row.get('ab_minus_pub30_pp'))} {fmt_ci(row.get('ci95_ab_minus_pub30_pp'))} | "
            f"{fmt_pp(row.get('ab_minus_pub150_pp'))} {fmt_ci(row.get('ci95_ab_minus_pub150_pp'))} | "
            f"{fmt_wtl(row.get('wtl_vs_meta'))} |"
        )
    lines.append("")

    # Table 4.2: Full Benchmark Regimes + Clean-Only Sensitivity
    lines.append("### 4.2 Full Benchmark Regimes & Clean-Only Sensitivity (`BR0–BR15`)")
    lines.append("")
    lines.append(
        "| Regime | `n` | **`clp_neon_ab`** | Same-VM `Meta` | Pub `VCS-30s` | Pub `VCS-150s` | "
        "**`AB − Meta` (pp, 95% CI)** | `AB − Pub30` (pp) | `AB − Pub150` (pp) | W / T / L | Clean-Only `AB − Meta` (`n`) |"
    )
    lines.append("|---|---:|---:|---:|---:|---:|---:|---:|---:|:---:|---:|")
    for label, key in [
        ("**`BR1–15` (Full 1,500 Standard)**", "BR1_15"),
        ("**`BR0–15` (All 1,600)**", "BR0_15"),
        ("`BR1–7` (Weakly Het., 700)", "BR1_7"),
        ("`BR8–15` (Strongly Het., 800)", "BR8_15"),
        ("`BR0` (Homogeneous, 100)", "BR0"),
    ]:
        row = summary.get(key)
        if not row or row.get("n", 0) == 0:
            continue
        clean_n = row.get("clean_paired_n") if mode == "paired" else row.get("clean_ab_n")
        lines.append(
            f"| {label} | {row['n']} | **{fmt_pct(row.get('ab_mean_pct'))}** | "
            f"{fmt_pct(row.get('meta_mean_pct'))} | {fmt_pct(row.get('pub_vcs30_mean_pct'))} | "
            f"{fmt_pct(row.get('pub_vcs150_mean_pct'))} | "
            f"**{fmt_pp(row.get('ab_minus_meta_pp'))}** {fmt_ci(row.get('ci95_ab_minus_meta_pp'))} | "
            f"{fmt_pp(row.get('ab_minus_pub30_pp'))} | {fmt_pp(row.get('ab_minus_pub150_pp'))} | "
            f"{fmt_wtl(row.get('wtl_vs_meta'))} | {fmt_pp(row.get('clean_ab_minus_meta_pp'))} (`{clean_n}`) |"
        )
    lines.append("")

    # Table 4.3: Per-Class Means
    by_class = summary.get("by_class") or {}
    if by_class:
        lines.append("### 4.3 Class-by-Class Results (`BR0–BR15`)")
        lines.append("")
        lines.append(
            "| Class | `n` | **`clp_neon_ab`** | Same-VM `Meta` | Pub `VCS-30s` | Pub `VCS-150s` | "
            "`AB − Meta` (pp) | `AB − Pub30` (pp) | `AB − Pub150` (pp) | W / T / L | Verified (AB/Meta) |"
        )
        lines.append("|---|---:|---:|---:|---:|---:|---:|---:|---:|:---:|:---:|")
        exact_class_diff: Dict[str, float] = {}
        if instances and mode == "paired":
            by_c_diffs: Dict[str, List[float]] = {}
            for inst_row in instances:
                cn = f"BR{inst_row['class']}"
                res = inst_row.get("results") or {}
                ab_v = (res.get("clp_neon_ab") or {}).get("volume")
                me_v = (res.get("metasolver") or {}).get("volume")
                if ab_v is not None and me_v is not None:
                    by_c_diffs.setdefault(cn, []).append(100.0 * (ab_v - me_v) / cvol_br)
            for cn, vals in by_c_diffs.items():
                if vals:
                    exact_class_diff[cn] = sum(vals) / len(vals)
        for c in range(16):
            cname = f"BR{c}"
            row = by_class.get(cname)
            if not row:
                continue
            ver_str = (
                f"{row.get('verified_ab')}/{row.get('verified_meta')}"
                if mode == "paired"
                else f"{row.get('verified_ab')}/—"
            )
            ab_meta_pp = exact_class_diff.get(cname, row.get("ab_minus_meta_pp"))
            lines.append(
                f"| `{cname}` | {row['n']} | **{fmt_pct(row.get('ab_mean_pct'))}** | "
                f"{fmt_pct(row.get('meta_mean_pct'))} | {fmt_pct(row.get('pub_vcs30_mean_pct'))} | "
                f"{fmt_pct(row.get('pub_vcs150_mean_pct'))} | {fmt_pp(ab_meta_pp)} | "
                f"{fmt_pp(row.get('ab_minus_pub30_pp'))} | {fmt_pp(row.get('ab_minus_pub150_pp'))} | "
                f"{fmt_wtl(row.get('wtl_vs_meta'))} | {ver_str} |"
            )

    return "\n".join(lines)


def _paired_t_ci95(vals: Sequence[float]) -> Optional[Dict[str, float]]:
    n = len(vals)
    if n < 2:
        return None
    mean = sum(vals) / n
    var = sum((x - mean) ** 2 for x in vals) / (n - 1)
    sd = math.sqrt(var)
    se = sd / math.sqrt(n)
    # Cornish-Fisher / exact t_{0.975, df} approximation (accurate to <1e-6 for df >= 100)
    df = n - 1
    z = 1.959963984540054
    t_crit = z + (z**3 + z) / (4.0 * df) + (5.0 * z**5 + 16.0 * z**3 + 3.0 * z) / (96.0 * df * df)
    hw = t_crit * se
    return {"n": n, "mean": mean, "lo": mean - hw, "hi": mean + hw}


def render_results_1600_md(merged: Dict[str, Any], manifest: Dict[str, Any]) -> str:
    """Deterministically generate clean staging results/RESULTS_1600.md from merged JSON + manifest."""
    cov = merged.get("coverage") or {}
    summary = merged.get("summary") or {}
    bij = merged.get("bijection_audit") or manifest.get("bijection_audit") or {}
    mode = merged.get("mode", "paired")
    tls = merged.get("time_limits_sec") or [30]
    tl_str = "/".join(f"{t:g}s" for t in tls)
    s0 = summary.get("BR0_15") or {}
    instances = merged.get("instances") or []
    cvol_br = 587 * 233 * 220

    def _clean_holdout_stats(min_class: int) -> Dict[str, Any]:
        ab_u: List[float] = []
        me_u: List[float] = []
        p30_u: List[float] = []
        p150_u: List[float] = []
        d_meta: List[float] = []
        d_p30: List[float] = []
        d_p150: List[float] = []
        w = t = l = 0
        for row in instances:
            if row.get("class", -1) < min_class or row.get("inst_index_1based", 0) % 10 == 1:
                continue
            res = row.get("results") or {}
            ab_r = res.get("clp_neon_ab") or {}
            me_r = res.get("metasolver") or {}
            if ab_r.get("contaminated") or me_r.get("contaminated"):
                continue
            ab_v = ab_r.get("volume")
            me_v = me_r.get("volume")
            if ab_v is None or me_v is None:
                continue
            au = 100.0 * ab_v / cvol_br
            mu = 100.0 * me_v / cvol_br
            ref = row.get("ref") or {}
            r30 = ref.get("vcs_30s_pct")
            r150 = ref.get("vcs_150s_pct")
            ab_u.append(au)
            me_u.append(mu)
            d_meta.append(au - mu)
            if r30 is not None:
                p30_u.append(r30)
                d_p30.append(au - r30)
            if r150 is not None:
                p150_u.append(r150)
                d_p150.append(au - r150)
            if ab_v > me_v:
                w += 1
            elif ab_v == me_v:
                t += 1
            else:
                l += 1
        n = len(d_meta)
        return {
            "n": n,
            "ab_mean_pct": sum(ab_u) / n if n else None,
            "meta_mean_pct": sum(me_u) / n if n else None,
            "pub_vcs30_mean_pct": sum(p30_u) / len(p30_u) if p30_u else None,
            "pub_vcs150_mean_pct": sum(p150_u) / len(p150_u) if p150_u else None,
            "ab_minus_meta_pp": sum(d_meta) / n if n else None,
            "ci95_ab_minus_meta_pp": _paired_t_ci95(d_meta),
            "ab_minus_pub30_pp": sum(d_p30) / len(d_p30) if d_p30 else None,
            "ci95_ab_minus_pub30_pp": _paired_t_ci95(d_p30),
            "ab_minus_pub150_pp": sum(d_p150) / len(d_p150) if d_p150 else None,
            "ci95_ab_minus_pub150_pp": _paired_t_ci95(d_p150),
            "wtl_vs_meta": [w, t, l],
        }

    lines: List[str] = [
        f"# 3D-CLP Full 1,600-Instance (`BR0–BR15`) Equal-{tl_str} SOTA Benchmark (`mode={mode}`)",
        "",
        f"- **Coverage:** `{cov.get('present')} / {cov.get('expected')}` instances (`missing={cov.get('missing')}`, `duplicates={cov.get('duplicates')}`, `complete={cov.get('complete_1600')}`)",
        f"- **Mode / Budget:** `{mode}` | `{tl_str}` | **Merged (UTC):** `{merged.get('utc_merged')}`",
        f"- **Independent Cleanroom Verification (`verify_sol_cleanroom.py`):** `clp_neon_ab`: **{s0.get('verified_ab')} / {s0.get('n')}**, `Metasolver`: **{s0.get('verified_meta')} / {s0.get('n')}**",
        f"- **1-to-1 Bijection & Swapped-Sol Audit:** **`{bij.get('verified_bijection_count')} / {bij.get('expected_sol_keys')}` PASS** (`missing={bij.get('missing_in_tarball')}`, `extra={bij.get('extra_in_tarball')}`, `errors={bij.get('error_count')}` across `16` tarballs)",
        f"- **Timing Contamination (`core_share < 0.95` or `steal_pct > 2.0%`):** `clp_neon_ab`: `{s0.get('contaminated_ab')} / {s0.get('n')}` (mean wall `{s0.get('ab_mean_wall_sec', 0.0):.3f}s`, mean core_share `{s0.get('ab_mean_core_share', 0.0):.4f}`, max steal `{s0.get('ab_max_steal_pct', 0.0):.3f}%`) | `Metasolver`: `{s0.get('contaminated_meta')} / {s0.get('n')}` (mean wall `{s0.get('meta_mean_wall_sec', 0.0):.3f}s`, mean core_share `{s0.get('meta_mean_core_share', 0.0):.4f}`, max steal `{s0.get('meta_max_steal_pct', 0.0):.3f}%`)",
        "",
        "## 1. Headline Summary (All Runs vs Clean-Only Sensitivity)",
        "",
        "| Regime | `n` | **`clp_neon_ab`** | Same-VM `Meta` | Pub `VCS-30s` | Pub `VCS-150s` | **`AB − Meta` (pp)** | **`AB − Pub30` (pp)** | **`AB − Pub150` (pp)** | W / T / L vs Meta | Clean-Only `AB` (`n`) | Clean-Only `AB − Meta` |",
        "|---|---:|---:|---:|---:|---:|---:|---:|---:|:---:|---:|---:|",
    ]
    for label, key in [
        ("**`BR1–15` (Full 1,500 Standard)**", "BR1_15"),
        ("**`BR0–15` (All 1,600)**", "BR0_15"),
        ("`BR1–7` (Weakly Het., 700)", "BR1_7"),
        ("`BR8–15` (Strongly Het., 800)", "BR8_15"),
        ("`BR0` (Homogeneous, 100)", "BR0"),
    ]:
        row = summary.get(key) or {}
        if not row:
            continue
        lines.append(
            f"| {label} | {row['n']} | **{fmt_pct(row.get('ab_mean_pct'))}** | {fmt_pct(row.get('meta_mean_pct'))} | "
            f"{fmt_pct(row.get('pub_vcs30_mean_pct'))} | {fmt_pct(row.get('pub_vcs150_mean_pct'))} | "
            f"**{fmt_pp(row.get('ab_minus_meta_pp'))}** | **{fmt_pp(row.get('ab_minus_pub30_pp'))}** | "
            f"**{fmt_pp(row.get('ab_minus_pub150_pp'))}** | {fmt_wtl(row.get('wtl_vs_meta'))} | "
            f"{fmt_pct(row.get('clean_ab_mean_pct'))} (`{row.get('clean_ab_n')}`) | {fmt_pp(row.get('clean_ab_minus_meta_pp'))} |"
        )
    lines.append("")

    c1337 = _clean_holdout_stats(1)
    c1427 = _clean_holdout_stats(0)
    lines.extend([
        "## 2. Unseen Holdout & Pilot-Excluded Regimes (Exact 95% Paired Student-t CIs — Astra #57)",
        "",
        f"> **Primary Timing-Clean Holdouts (`core_share >= 0.95`, `steal_pct <= 2.0%` on both arms; `clp_neon_ab` native `28.0s` / mean wall `{s0.get('ab_mean_wall_sec', 0.0):.3f}s` vs `Metasolver` native `30s` / mean wall `{s0.get('meta_mean_wall_sec', 0.0):.3f}s`):**",
        f"> - **Clean Unseen `BR1–15` (`n = {c1337['n']:,}`):** **`{fmt_pp(c1337['ab_minus_meta_pp'])} pp`** (`95% CI {fmt_ci(c1337['ci95_ab_minus_meta_pp'])}`, **`{c1337['wtl_vs_meta'][0]:,} / {c1337['wtl_vs_meta'][1]} / {c1337['wtl_vs_meta'][2]}`**)",
        f"> - **Clean Unseen `BR0–15` (`n = {c1427['n']:,}`):** **`{fmt_pp(c1427['ab_minus_meta_pp'])} pp`** (`95% CI {fmt_ci(c1427['ci95_ab_minus_meta_pp'])}`, **`{c1427['wtl_vs_meta'][0]:,} / {c1427['wtl_vs_meta'][1]} / {c1427['wtl_vs_meta'][2]}`**)",
        ">",
        f"> Full unseen cohorts (descriptive, including the {s0.get('contaminated_ab', 0)} contaminated pairs) and pilot-excluded subsets are reported alongside below:",
        "",
        "| Holdout Regime | Role | `n` | **`clp_neon_ab`** | Same-VM `Meta` | Pub `VCS-30s` | Pub `VCS-150s` | **`AB − Meta` (pp, 95% CI)** | **`AB − Pub30` (pp, 95% CI)** | **`AB − Pub150` (pp, 95% CI)** | W / T / L vs Meta |",
        "|---|---|---:|---:|---:|---:|---:|---:|---:|---:|:---:|",
    ])
    for label, role, row, bold_delta in [
        ("**`CLEAN_UNSEEN_1337_BR1_15`** (`inst % 10 != 1`, both arms clean)", "**PRIMARY (30s, timing-clean)**", c1337, True),
        ("**`CLEAN_UNSEEN_1427_BR0_15`** (`inst % 10 != 1`, both arms clean)", "**PRIMARY (30s, timing-clean)**", c1427, True),
        ("`UNSEEN_1350_BR1_15` (`inst % 10 != 1`, full cohort)", "Descriptive (30s)", summary.get("UNSEEN_1350_BR1_15") or {}, False),
        ("`UNSEEN_1440_BR0_15` (`inst % 10 != 1`, full cohort)", "Descriptive (30s)", summary.get("UNSEEN_1440_BR0_15") or {}, False),
        ("`UNSEEN_1320_NOPILOT_BR1_15` (excl. `#6,#56`)", "Pilot-Excluded", summary.get("UNSEEN_1320_NOPILOT_BR1_15") or {}, False),
        ("`UNSEEN_1410_NOPILOT_BR0_15` (excl. `#6,#56`)", "Pilot-Excluded", summary.get("UNSEEN_1410_NOPILOT_BR0_15") or {}, False),
    ]:
        if not row or not row.get("n"):
            continue
        delta_cell = f"**{fmt_pp(row.get('ab_minus_meta_pp'))}** {fmt_ci(row.get('ci95_ab_minus_meta_pp'))}" if bold_delta else f"{fmt_pp(row.get('ab_minus_meta_pp'))} {fmt_ci(row.get('ci95_ab_minus_meta_pp'))}"
        lines.append(
            f"| {label} | {role} | {row['n']} | **{fmt_pct(row.get('ab_mean_pct'))}** | {fmt_pct(row.get('meta_mean_pct'))} | "
            f"{fmt_pct(row.get('pub_vcs30_mean_pct'))} | {fmt_pct(row.get('pub_vcs150_mean_pct'))} | "
            f"{delta_cell} | {fmt_pp(row.get('ab_minus_pub30_pp'))} {fmt_ci(row.get('ci95_ab_minus_pub30_pp'))} | "
            f"{fmt_pp(row.get('ab_minus_pub150_pp'))} {fmt_ci(row.get('ci95_ab_minus_pub150_pp'))} | {fmt_wtl(row.get('wtl_vs_meta'))} |"
        )
    lines.append("")

    # Class-by-class table using exact per-instance volume difference (avoids BR15 +1.0248 rounding artifact)
    by_class = summary.get("by_class") or {}
    exact_class_diff: Dict[str, float] = {}
    by_c_diffs: Dict[str, List[float]] = {}
    for inst_row in instances:
        cn = f"BR{inst_row['class']}"
        res = inst_row.get("results") or {}
        ab_v = (res.get("clp_neon_ab") or {}).get("volume")
        me_v = (res.get("metasolver") or {}).get("volume")
        if ab_v is not None and me_v is not None:
            by_c_diffs.setdefault(cn, []).append(100.0 * (ab_v - me_v) / cvol_br)
    for cn, vals in by_c_diffs.items():
        if vals:
            exact_class_diff[cn] = sum(vals) / len(vals)

    lines.extend([
        "## 3. Complete Class-by-Class Table (`BR0` – `BR15`)",
        "",
        "| Class | `n` | **`clp_neon_ab`** | Same-VM `Meta` | Pub `VCS-30s` | Pub `VCS-150s` | `AB − Meta` (pp) | `AB − Pub30` (pp) | `AB − Pub150` (pp) | W / T / L vs Meta | Ver (AB/Meta) | Contam (AB/Meta) |",
        "|---|---:|---:|---:|---:|---:|---:|---:|---:|:---:|:---:|:---:|",
    ])
    for c in range(16):
        cname = f"BR{c}"
        row = by_class.get(cname) or {}
        if not row:
            continue
        ab_meta_pp = exact_class_diff.get(cname, row.get("ab_minus_meta_pp"))
        lines.append(
            f"| `{cname}` | {row['n']} | **{fmt_pct(row.get('ab_mean_pct'))}** | {fmt_pct(row.get('meta_mean_pct'))} | "
            f"{fmt_pct(row.get('pub_vcs30_mean_pct'))} | {fmt_pct(row.get('pub_vcs150_mean_pct'))} | "
            f"{fmt_pp(ab_meta_pp)} | {fmt_pp(row.get('ab_minus_pub30_pp'))} | {fmt_pp(row.get('ab_minus_pub150_pp'))} | "
            f"{fmt_wtl(row.get('wtl_vs_meta'))} | {row.get('verified_ab')}/{row.get('verified_meta')} | "
            f"{row.get('contaminated_ab', 0)}/{row.get('contaminated_meta', 0)} |"
        )
    lines.append("")

    ab_first = [r["diff_ab_minus_meta_pp"] for r in instances if r.get("order") == "ab_first" and r.get("diff_ab_minus_meta_pp") is not None]
    me_first = [r["diff_ab_minus_meta_pp"] for r in instances if r.get("order") == "meta_first" and r.get("diff_ab_minus_meta_pp") is not None]
    lines.extend([
        "## 4. Order Balance & Shard Provenance",
        "",
        f"- `ab_first` (`n={len(ab_first)}`): mean `AB − Meta` = `{fmt_pp(sum(ab_first) / len(ab_first) if ab_first else None)} pp`",
        f"- `meta_first` (`n={len(me_first)}`): mean `AB − Meta` = `{fmt_pp(sum(me_first) / len(me_first) if me_first else None)} pp`",
        "",
        "| Shard | Status | `n` | Classes | CPU Model | `clp_neon_ab` SHA-256 |",
        "|---:|---|---:|---|---|---|",
    ])
    for sh in manifest.get("shards") or []:
        sha = (sh.get("binaries") or {}).get("clp_neon_ab_sha256", "")
        classes_str = ", ".join(sh.get("classes") or [])
        lines.append(
            f"| {sh.get('shard')} | `{sh.get('status')}` | {sh.get('completed_instances')} | "
            f"`{classes_str}` | `{sh.get('cpu_model')}` | `{sha[:16]}...` |"
        )
    return "\n".join(lines) + "\n"


def inject_into_readme(readme_path: Path, block: str) -> None:
    text = readme_path.read_text(encoding="utf-8")
    i0 = text.find(START_MARKER)
    i1 = text.find(END_MARKER)
    if i0 == -1 or i1 == -1 or i1 < i0:
        raise RuntimeError(
            f"README.md is missing valid {START_MARKER} ... {END_MARKER} markers."
        )
    new_text = (
        text[: i0 + len(START_MARKER)]
        + "\n"
        + block.rstrip("\n")
        + "\n"
        + text[i1:]
    )
    readme_path.write_text(new_text, encoding="utf-8")


def verify_frozen_hashes(stage_dir: Path) -> None:
    for rel, expected in FROZEN_SHA256.items():
        p = stage_dir / rel
        if not p.is_file():
            raise FileNotFoundError(f"Missing frozen file: {p}")
        got = sha256_file(p)
        if got != expected:
            raise RuntimeError(f"SHA-256 mismatch for {rel}: got {got}, expected {expected}")
        print(f"[SHA256 OK] {rel}  {got}")


def run_verifier_self_test(stage_dir: Path) -> None:
    verifier = stage_dir / "verify" / "verify_sol_cleanroom.py"
    proc = subprocess.run(
        [sys.executable, str(verifier), "--self-test"],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        raise RuntimeError(
            f"verify_sol_cleanroom.py --self-test failed (rc={proc.returncode}):\n"
            f"{proc.stdout}\n{proc.stderr}"
        )
    if "3/3 positive PASS, 10/10 negative tamper controls REJECTED." not in proc.stdout:
        raise RuntimeError(
            f"Unexpected --self-test summary:\n{proc.stdout}"
        )
    print("[SELFTEST OK] verify_sol_cleanroom.py: 3/3 positive PASS, 10/10 negative tamper controls REJECTED.")


def write_sha256sums(stage_dir: Path) -> Path:
    entries: List[str] = []
    for p in sorted(stage_dir.rglob("*")):
        if not p.is_file():
            continue
        rel = p.relative_to(stage_dir).as_posix()
        if rel == "SHA256SUMS.txt" or "/__pycache__/" in f"/{rel}":
            continue
        entries.append(f"{sha256_file(p)}  {rel}")
    out = stage_dir / "SHA256SUMS.txt"
    out.write_text("\n".join(entries) + "\n", encoding="utf-8")
    print(f"[CHECKSUMS] Wrote {len(entries)} entries to {out.name}")
    return out


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        description="Inject verified Full-1600 3D-CLP benchmark results into the MIT release staging directory."
    )
    parser.add_argument(
        "--run-dir",
        type=Path,
        default=DEFAULT_RUN_DIR,
        help=f"Run directory containing RESULTS_1600.md, results_1600_merged.json, MANIFEST_1600.json (default: {DEFAULT_RUN_DIR})",
    )
    parser.add_argument("--results-md", type=Path, default=None, help="Optional override path to RESULTS_1600.md")
    parser.add_argument("--merged-json", type=Path, default=None, help="Optional override path to results_1600_merged.json")
    parser.add_argument("--manifest-json", type=Path, default=None, help="Optional override path to MANIFEST_1600.json")
    parser.add_argument(
        "--copy-merged-json",
        action="store_true",
        default=True,
        help="Copy results_1600_merged.json into results/ (enabled by default for direct --verify-bijection replay)",
    )
    parser.add_argument(
        "--allow-partial",
        action="store_true",
        help="Allow populating from a partial (<1,600) run (for dry-run testing only)",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Validate inputs, frozen hashes, and self-test without modifying README.md or results/",
    )
    args = parser.parse_args(argv)

    results_md = args.results_md
    merged_json = args.merged_json or (args.run_dir / "results_1600_merged.json")
    manifest_json = args.manifest_json or (args.run_dir / "MANIFEST_1600.json")

    required_inputs = [merged_json, manifest_json]
    if results_md is not None:
        required_inputs.append(results_md)
    for p in required_inputs:
        if not p.is_file():
            raise FileNotFoundError(f"Required Full-1600 artifact not found: {p}")

    merged = json.loads(merged_json.read_text(encoding="utf-8"))
    manifest = json.loads(manifest_json.read_text(encoding="utf-8"))

    cov = merged.get("coverage") or {}
    if not args.allow_partial and not cov.get("complete_1600", False):
        raise RuntimeError(
            f"Refusing to populate incomplete run ({cov.get('present')}/{cov.get('expected')}, "
            f"missing={cov.get('missing')}, duplicates={cov.get('duplicates')}). "
            "Wait for completion or pass --allow-partial."
        )

    bij = merged.get("bijection_audit") or manifest.get("bijection_audit")
    if bij is None:
        if not args.allow_partial:
            raise RuntimeError("Missing bijection_audit in merged JSON / manifest.")
    else:
        if not bij.get("all_ok", False):
            raise RuntimeError(f"Bijection audit did NOT pass: {bij}")
        if not args.allow_partial and merged.get("mode") == "paired":
            if bij.get("verified_bijection_count") != 3200 or bij.get("expected_sol_keys") != 3200:
                raise RuntimeError(
                    f"Expected 3200/3200 paired bijection certificates, got "
                    f"{bij.get('verified_bijection_count')}/{bij.get('expected_sol_keys')}"
                )

    verify_frozen_hashes(STAGE_DIR)
    run_verifier_self_test(STAGE_DIR)

    block = render_1600_block(merged, manifest)

    if args.dry_run:
        print("[DRY-RUN] Validation passed. Rendered block preview:")
        print(block[:1200])
        return 0

    results_dir = STAGE_DIR / "results"
    results_dir.mkdir(parents=True, exist_ok=True)

    dst_md = results_dir / "RESULTS_1600.md"
    dst_manifest = results_dir / "MANIFEST_1600.json"
    if results_md is not None:
        shutil.copy2(results_md, dst_md)
        print(f"[COPIED] {dst_md.relative_to(STAGE_DIR)} ({sha256_file(dst_md)[:16]}...)")
    else:
        dst_md.write_text(render_results_1600_md(merged, manifest), encoding="utf-8")
        print(f"[GENERATED] {dst_md.relative_to(STAGE_DIR)} ({sha256_file(dst_md)[:16]}...)")
    shutil.copy2(manifest_json, dst_manifest)
    print(f"[COPIED] {dst_manifest.relative_to(STAGE_DIR)} ({sha256_file(dst_manifest)[:16]}...)")

    if args.copy_merged_json:
        dst_merged = results_dir / "results_1600_merged.json"
        shutil.copy2(merged_json, dst_merged)
        print(f"[COPIED] {dst_merged.relative_to(STAGE_DIR)} ({sha256_file(dst_merged)[:16]}...)")

    inject_into_readme(STAGE_DIR / "README.md", block)
    print("[UPDATED] README.md populated from Full-1600 results.")

    write_sha256sums(STAGE_DIR)
    print("[DONE] Release staging package populated and verified.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
