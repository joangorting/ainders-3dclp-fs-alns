#!/usr/bin/env python3
"""
Deterministic Off-BR + EUR Pallet 3D-CLP Benchmark Generator (Fable #2039 Point #3).

Generates fresh Bischoff-Ratcliff-style instances with K in {4, 7, 11, 13, 17, 25, 35}:
  - 7 files in BR container (587 x 233 x 220), 25 instances each = 175 instances
  - 7 files on EUR pallet (1200 x 800 x 1800 mm, scaled box ranges), 25 instances each = 175 instances
Total: 350 strictly fresh instances spanning every off-BR boundary K gap.

Output format: exact standard Bischoff-Ratcliff (BR) text format compatible with
both `clp_neon_ab_scaled`, `BSG_CLP_patched`, and `verify_sol_cleanroom.py`.
"""
from __future__ import annotations

import hashlib
import json
import random
from pathlib import Path

ROOT = Path("/Users/joan/logistics-opt-lab/3d-bin-packing/track_b_neon/off_br_pallet_exam")
DATA_DIR = ROOT / "data"

K_VALUES = [4, 7, 11, 13, 17, 25, 35]
N_PER_CELL = 25
MASTER_SEED = 20261209

CONTAINERS = {
    # Standard Bischoff-Ratcliff container
    "OFFBR": {
        "dims": (587, 233, 220),
        "dx_range": (30, 120),
        "dy_range": (25, 100),
        "dz_range": (20, 80),
        "unit": "cm-like (BR standard)",
    },
    # Standard EUR pallet (1200 x 800 x 1800 mm), box ranges scaled by (V_eur / V_br)^(1/3) = 3.858
    # (~11.5-46.5 cm x 9.5-38.5 cm x 7.5-31.0 cm retail cartons -> ~130 boxes/pallet)
    "EURPAL": {
        "dims": (1200, 800, 1800),
        "dx_range": (115, 465),
        "dy_range": (95, 385),
        "dz_range": (75, 310),
        "unit": "mm (EUR pallet 1200x800x1800)",
    },
}


def gen_instance(rng: random.Random, cfg: dict, K: int) -> tuple[tuple[int, int, int], list[tuple[int, int, int, int, int, int, int, int]]]:
    L, W, H = cfg["dims"]
    V = L * W * H
    # Sample K box types (sorted dx >= dy >= dz, Bischoff-Ratcliff stability orientation rule d_i <= 2*dz)
    types = []
    for tid in range(1, K + 1):
        d1 = rng.randint(*cfg["dx_range"])
        d2 = rng.randint(*cfg["dy_range"])
        d3 = rng.randint(*cfg["dz_range"])
        dx, dy, dz = sorted((d1, d2, d3), reverse=True)
        o1 = 1 if dx <= 2 * dz else 0
        o2 = 1 if dy <= 2 * dz else 0
        o3 = 1
        types.append([tid, dx, o1, dy, o2, dz, o3, 1])

    # Check base volume (if K=35 with large boxes ever exceeded V, resample once)
    tot_vol = sum(t[1] * t[3] * t[5] * t[7] for t in types)
    while tot_vol > V:
        types = []
        for tid in range(1, K + 1):
            d1 = rng.randint(*cfg["dx_range"])
            d2 = rng.randint(*cfg["dy_range"])
            d3 = rng.randint(*cfg["dz_range"])
            dx, dy, dz = sorted((d1, d2, d3), reverse=True)
            o1 = 1 if dx <= 2 * dz else 0
            o2 = 1 if dy <= 2 * dz else 0
            o3 = 1
            types.append([tid, dx, o1, dy, o2, dz, o3, 1])
        tot_vol = sum(t[1] * t[3] * t[5] * t[7] for t in types)

    # Greedily add random box copies while fitting inside container volume V (exact BR style)
    while True:
        fitting = [i for i, t in enumerate(types) if tot_vol + t[1] * t[3] * t[5] <= V]
        if not fitting:
            break
        pick = rng.choice(fitting)
        types[pick][7] += 1
        tot_vol += types[pick][1] * types[pick][3] * types[pick][5]

    return (L, W, H), [tuple(t) for t in types]


def sha256_file(p: Path) -> str:
    h = hashlib.sha256()
    with p.open("rb") as fh:
        for chunk in iter(lambda: fh.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def main() -> None:
    DATA_DIR.mkdir(parents=True, exist_ok=True)
    manifest = {
        "master_seed": MASTER_SEED,
        "k_values": K_VALUES,
        "n_per_cell": N_PER_CELL,
        "total_instances": len(CONTAINERS) * len(K_VALUES) * N_PER_CELL,
        "files": [],
    }

    for cname, cfg in CONTAINERS.items():
        for K in K_VALUES:
            fname = f"{cname}_K{K}.txt"
            fpath = DATA_DIR / fname
            seed_base = MASTER_SEED + (0 if cname == "OFFBR" else 100000) + K * 1000
            lines = [f" {N_PER_CELL}"]
            vol_ratios = []
            nboxes = []
            for inst_id in range(1, N_PER_CELL + 1):
                inst_seed = seed_base + inst_id
                rng = random.Random(inst_seed)
                (L, W, H), types = gen_instance(rng, cfg, K)
                lines.append(f" {inst_id} {inst_seed}")
                lines.append(f" {L} {W} {H}")
                lines.append(f" {K}")
                vol = 0
                nb = 0
                for t in types:
                    lines.append(f" {t[0]} {t[1]} {t[2]} {t[3]} {t[4]} {t[5]} {t[6]} {t[7]}")
                    vol += t[1] * t[3] * t[5] * t[7]
                    nb += t[7]
                vol_ratios.append(vol / (L * W * H))
                nboxes.append(nb)

            fpath.write_text("\n".join(lines) + "\n", encoding="utf-8")
            rec = {
                "file": fname,
                "container": cname,
                "dims": list(cfg["dims"]),
                "K": K,
                "n_instances": N_PER_CELL,
                "mean_vol_ratio": round(sum(vol_ratios) / len(vol_ratios), 5),
                "min_vol_ratio": round(min(vol_ratios), 5),
                "mean_boxes": round(sum(nboxes) / len(nboxes), 2),
                "sha256": sha256_file(fpath),
            }
            manifest["files"].append(rec)
            print(f"{fname:16s} | mean_vol={rec['mean_vol_ratio']:.4f} | mean_boxes={rec['mean_boxes']:6.1f} | sha={rec['sha256'][:12]}")

    (ROOT / "manifest_instances.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    print(f"Generated {manifest['total_instances']} instances -> {DATA_DIR}")


if __name__ == "__main__":
    main()
