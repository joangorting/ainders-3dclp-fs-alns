#!/usr/bin/env python3
"""
Standalone Cleanroom Replay Verifier for All Bundled 3D-CLP Evidence Suites.

Enforces strict 1-to-1 physical-member <-> logical-key bijection, rejects
non-regular tar entries, noncanonical path spellings (e.g., leading `./` or
zero-padded IDs), wrong-class archive placement, duplicate physical members,
duplicate logical rows, missing/extra archive members, unexpected non-.sol
members, non-integral counts, and non-finite percentages; verifies exact
SHA-256 checksums of external BR0..BR15 inputs and `.sol` certificates, exact
integer box counts / packed volumes / utilizations, and full 100%-support C1
geometry replay via `verify/verify_sol_cleanroom.py` across:
  1. Full-1600 equal-30s paired exam (`BR0-BR15`, 1,600 pairs = 3,200 `.sol` files)
  2. Pilot-150s 3-arm unseen exam (`BR1-BR15 x {6, 56}`, 30 triples = 90 `.sol` files)
  3. Studio clean 150s unseen confirmatory exam (`BR1-BR15 x 10`, 150 pairs = 300 `.sol` files)
  4. Off-BR + EUR-pallet 30s generalization exam (`14 cells x 25`, 350 pairs = 700 `.sol` files)

Total replayed certificates: 4,290 / 4,290 (zero external dependencies).
"""
from __future__ import annotations

import argparse
import hashlib
import importlib.util
import io
import json
import math
import pathlib
import re
import sys
import tarfile
import tempfile
from typing import Dict, List, Mapping, Optional, Sequence, Set, Tuple

STAGE_DIR = pathlib.Path(__file__).resolve().parent

EXPECTED_BR_SHA256: Dict[int, str] = {
    0: "f2d77ef65e2d1ff6a49da436f8660d8fabc463037576ce6e5b67a963fae06202",
    1: "5d9eb434f06ca408fc2738d7d200f4f699c590e7fbcb2ee670c0cee3cfca8917",
    2: "cc763b3c3f460624ad8d1d240dd6fd21e99e1cb9ad6ed2cd4522135ee74d018a",
    3: "0a02c49e94158a02693d22cf52776b94919705e0e272a18435a522b37d2e24bf",
    4: "bb1de1a8256b33be3989f538a415a6e0cc25c2e484c40869fb6952a05188dee4",
    5: "d7debf833ef56c2fa4c26e1f014306b869c715235fd8a9f29069ce074ce17509",
    6: "51ba71a092113296d0dadf630cee30acd8342a5684dfc27758893f605c4ab0c7",
    7: "1bf0128243805361cc280d6d6c50a50cbfe08760be19786cc2a533342cb5e715",
    8: "5c9824780eca22aab9298e2ef45c5d181e7a7a96129943addc79a0118287902b",
    9: "49926c26aff96b2dcfe3f98c162edb1f3666de41ed3e043718c866d03b55eeca",
    10: "8097a2f5d82470f7c5d7f196e16447f140048dd51f5a7c22dbc282ddfe759b02",
    11: "7bd31f975a0460ca1051e4e28f649fdb42eac2fb0c732869e03fdfa81241ce04",
    12: "c7d0e32666c176b015b77e27e0d555ce6d5d1a88691bd869b53b78c106dda54d",
    13: "d2a454cf60198d4ed1acf6b9a613f6f9f94f610bb3bc7e00e1c52f84528bc121",
    14: "bd036b3ddabaa47a4692c67419717e5980d1684f9a1f8b0ed6c9d50fb92bb90f",
    15: "598dc5d805000c856b2c802296633a11ff90e7bdb849c72d00212272cc3a2f6f",
}

EXPECTED_PILOT_KEYS: Set[Tuple[int, int, str]] = {
    (c, i, arm)
    for c in range(1, 16)
    for i in (6, 56)
    for arm in ("ab_as_is", "ab_scaled", "metasolver")
}

EXPECTED_STUDIO_KEYS: Set[Tuple[int, int, str]] = {
    (c, i, arm)
    for c in range(1, 16)
    for i in (2, 7, 12, 27, 32, 52, 57, 62, 77, 82)
    for arm in ("ab_scaled", "metasolver")
}

OFFBR_CELLS: Tuple[str, ...] = tuple(
    f"{cont}_K{k}"
    for cont in ("OFFBR", "EURPAL")
    for k in (4, 7, 11, 13, 17, 25, 35)
)

_CLASS_NAME_RE = re.compile(r"^BR(0|[1-9][0-9]*)$")
_SHA256_HEX_RE = re.compile(r"^[0-9a-f]{64}$")


def _require_strict_int(value: object, label: str) -> int:
    if type(value) is not int:
        raise RuntimeError(f"Expected strict integer for {label}, got {value!r} ({type(value).__name__})")
    return value


def _require_finite_float(value: object, label: str) -> float:
    if isinstance(value, bool) or not isinstance(value, (int, float)):
        raise RuntimeError(f"Expected finite number for {label}, got {value!r} ({type(value).__name__})")
    fval = float(value)
    if not math.isfinite(fval):
        raise RuntimeError(f"Expected finite number for {label}, got non-finite {value!r}")
    return fval


def _require_sha256_hex(value: object, label: str) -> str:
    if not isinstance(value, str) or not _SHA256_HEX_RE.match(value):
        raise RuntimeError(f"Expected 64-char lowercase hex SHA-256 for {label}, got {value!r}")
    return value


def verify_br_inputs(br_dir: pathlib.Path) -> None:
    """Verify presence and exact pinned SHA-256 digests of BR0.txt..BR15.txt."""
    for c in range(16):
        p = br_dir / f"BR{c}.txt"
        if not p.is_file():
            raise FileNotFoundError(f"Required BR file not found: {p} (pass --br-dir /path/to/BR)")
        got = hashlib.sha256(p.read_bytes()).hexdigest()
        exp = EXPECTED_BR_SHA256[c]
        if got != exp:
            raise RuntimeError(f"BR{c}.txt SHA-256 mismatch in {br_dir}: got {got}, expected {exp}")


def load_cleanroom_module():
    vpath = STAGE_DIR / "verify" / "verify_sol_cleanroom.py"
    spec = importlib.util.spec_from_file_location("verify_sol_cleanroom", vpath)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"Cannot load {vpath}")
    mod = importlib.util.module_from_spec(spec)
    sys.modules["verify_sol_cleanroom"] = mod
    spec.loader.exec_module(mod)
    return mod


def _validate_raw_member_path(raw_name: str, tar_name: str, *, allow_subdirs: bool) -> None:
    if not raw_name:
        raise RuntimeError(f"Empty member name in {tar_name}")
    if raw_name.startswith("/") or raw_name.startswith(".") or "\\" in raw_name or "//" in raw_name:
        raise RuntimeError(f"Noncanonical archive member path {raw_name!r} in {tar_name}")
    parts = raw_name.split("/")
    if any(p in ("", ".", "..") for p in parts):
        raise RuntimeError(f"Noncanonical path segment in {raw_name!r} ({tar_name})")
    if not allow_subdirs and len(parts) != 1:
        raise RuntimeError(f"Unexpected nested path {raw_name!r} in flat archive {tar_name}")
    if allow_subdirs and len(parts) != 2:
        raise RuntimeError(f"Expected single directory level for {raw_name!r} in {tar_name}")


def read_strict_sol_tar(
    tar_path: pathlib.Path,
    *,
    allow_subdirs: bool,
    expected_sol_names: Set[str],
    allowed_non_sol_names: Optional[Set[str]] = None,
) -> Dict[str, bytes]:
    """Read archive members with strict raw member-type and exact canonical-path validation."""
    if not tar_path.is_file():
        raise RuntimeError(f"Archive not found: {tar_path}")
    allowed_non_sol = allowed_non_sol_names if allowed_non_sol_names is not None else set()
    seen_all: Set[str] = set()
    members: Dict[str, bytes] = {}
    with tarfile.open(tar_path, "r:gz") as tf:
        for m in tf.getmembers():
            raw_name = m.name
            if not m.isfile():
                raise RuntimeError(
                    f"Non-regular archive member {raw_name!r} (type={m.type!r}) in {tar_path.name}"
                )
            _validate_raw_member_path(raw_name, tar_path.name, allow_subdirs=allow_subdirs)
            if raw_name in seen_all:
                raise RuntimeError(f"Duplicate physical member {raw_name!r} in {tar_path.name}")
            seen_all.add(raw_name)
            if raw_name.endswith(".sol"):
                if raw_name not in expected_sol_names:
                    raise RuntimeError(
                        f"Unexpected or misfiled .sol member {raw_name!r} in {tar_path.name}"
                    )
                fh = tf.extractfile(m)
                if fh is None:
                    raise RuntimeError(f"Cannot read member {raw_name!r} in {tar_path.name}")
                members[raw_name] = fh.read()
            else:
                if raw_name not in allowed_non_sol:
                    raise RuntimeError(
                        f"Unexpected non-.sol member {raw_name!r} in {tar_path.name}"
                    )
    if set(members.keys()) != expected_sol_names:
        missing = sorted(expected_sol_names - set(members.keys()))[:5]
        extra = sorted(set(members.keys()) - expected_sol_names)[:5]
        raise RuntimeError(
            f"Archive {tar_path.name} .sol member set mismatch: missing={missing}, extra={extra}"
        )
    return members


def verify_full1600(
    vmod,
    br_dir: pathlib.Path,
    *,
    merged_json: Optional[pathlib.Path] = None,
    tars_by_class: Optional[Mapping[int, pathlib.Path]] = None,
    expected_classes: Sequence[int] = tuple(range(16)),
    expected_inst_ids: Sequence[int] = tuple(range(1, 101)),
    expected_budget_sec: float = 30.0,
) -> Dict[str, object]:
    merged_json = merged_json or (STAGE_DIR / "results" / "results_1600_merged.json")
    sols_dir = STAGE_DIR / "results" / "sols_full1600_30s"
    if tars_by_class is None:
        class_tars = {c: sols_dir / f"sols_BR{c}.tar.gz" for c in expected_classes}
    else:
        class_tars = dict(tars_by_class)
        if set(class_tars.keys()) != set(expected_classes):
            raise RuntimeError(
                f"Full-1600 class tarball map mismatch: got {sorted(class_tars.keys())}, "
                f"expected {sorted(expected_classes)}"
            )

    # 1. Independently validate Full-1600 JSON schema, exact population, fixed budget, and score types
    data = json.loads(merged_json.read_text(encoding="utf-8"))
    if data.get("mode") != "paired":
        raise RuntimeError(f"Full-1600 expected mode='paired', got {data.get('mode')!r}")
    tls = data.get("time_limits_sec")
    if not isinstance(tls, list) or len(tls) != 1 or _require_finite_float(tls[0], "time_limits_sec[0]") != expected_budget_sec:
        raise RuntimeError(f"Full-1600 expected time_limits_sec={[expected_budget_sec]!r}, got {tls!r}")

    rows = data.get("instances")
    if not isinstance(rows, list):
        raise RuntimeError(f"Full-1600 missing list field 'instances' in {merged_json}")

    br_cache: Dict[int, Dict[int, object]] = {}
    for c in expected_classes:
        br_cache[c] = vmod.load_br_file(br_dir / f"BR{c}.txt")

    expected_logical: Set[Tuple[int, int, str]] = {
        (c, i, solver)
        for c in expected_classes
        for i in expected_inst_ids
        for solver in ("clp_neon_ab", "metasolver")
    }
    seen_logical: Set[Tuple[int, int, str]] = set()

    for idx, row in enumerate(rows):
        cls_idx = _require_strict_int(row.get("class"), f"full1600 row[{idx}].class")
        inst_id = _require_strict_int(row.get("inst_index_1based"), f"full1600 row[{idx}].inst_index_1based")
        budget = _require_finite_float(row.get("budget_sec"), f"full1600 row[{idx}].budget_sec")
        if budget != expected_budget_sec:
            raise RuntimeError(
                f"Full-1600 row[{idx}] BR{cls_idx}#{inst_id} budget_sec={budget} != {expected_budget_sec}"
            )
        if cls_idx not in br_cache or inst_id not in br_cache[cls_idx]:
            raise RuntimeError(f"Full-1600 row[{idx}] unexpected instance BR{cls_idx}#{inst_id}")
        inst = br_cache[cls_idx][inst_id]
        results_obj = row.get("results")
        if not isinstance(results_obj, dict):
            raise RuntimeError(f"Full-1600 row[{idx}] missing results dict")
        for solver in ("clp_neon_ab", "metasolver"):
            lkey = (cls_idx, inst_id, solver)
            if lkey in seen_logical:
                raise RuntimeError(f"Full-1600 duplicate logical key {lkey}")
            seen_logical.add(lkey)
            if solver not in results_obj or not isinstance(results_obj[solver], dict):
                raise RuntimeError(f"Full-1600 row[{idx}] missing solver {solver!r}")
            sr = results_obj[solver]
            canonical = f"BR{cls_idx}_{inst_id}/{solver}.sol"
            raw_fname = sr.get("sol_filename")
            if not isinstance(raw_fname, str) or raw_fname != canonical:
                raise RuntimeError(
                    f"Full-1600 noncanonical sol_filename {raw_fname!r} != {canonical!r}"
                )
            _require_sha256_hex(sr.get("sol_sha256"), f"full1600 {canonical}.sol_sha256")
            boxes = _require_strict_int(sr.get("boxes"), f"full1600 {canonical}.boxes")
            if sr.get("box_count") is not None:
                box_count = _require_strict_int(sr.get("box_count"), f"full1600 {canonical}.box_count")
                if box_count != boxes:
                    raise RuntimeError(f"Full-1600 {canonical} boxes={boxes} != box_count={box_count}")
            vol = _require_strict_int(sr.get("volume"), f"full1600 {canonical}.volume")
            util_pct = _require_finite_float(sr.get("utilization_pct"), f"full1600 {canonical}.utilization_pct")
            exact_util = 100.0 * vol / inst.container_volume
            if abs(exact_util - util_pct) > 1e-4:
                raise RuntimeError(
                    f"Full-1600 {canonical} utilization_pct={util_pct} != exact {exact_util:.6f}"
                )

    if seen_logical != expected_logical:
        missing = sorted(expected_logical - seen_logical)[:5]
        extra = sorted(seen_logical - expected_logical)[:5]
        raise RuntimeError(f"Full-1600 logical key set mismatch: missing={missing}, extra={extra}")

    # 2. Enforce strict per-class tarball physical membership BEFORE calling frozen cleanroom verifier
    tars: List[pathlib.Path] = []
    for c in expected_classes:
        tp = class_tars[c]
        exp_sols_c = {
            f"BR{c}_{i}/{solver}.sol"
            for i in expected_inst_ids
            for solver in ("clp_neon_ab", "metasolver")
        }
        allowed_non_sol_c = {f"BR{c}_{i}/clp_neon_ab_stats.json" for i in expected_inst_ids}
        read_strict_sol_tar(
            tp,
            allow_subdirs=True,
            expected_sol_names=exp_sols_c,
            allowed_non_sol_names=allowed_non_sol_c,
        )
        tars.append(tp)

    # 3. Full cleanroom bijection + geometry replay via frozen verify_sol_cleanroom.py
    rep = vmod.verify_bijection(br_dir, merged_json, tars)
    if not rep.get("all_ok") or rep.get("verified_bijection_count") != len(expected_logical):
        raise RuntimeError(f"Full-1600 bijection replay failed: {rep}")
    return {"suite": "full1600_30s_paired", "verified": rep["verified_bijection_count"], "all_ok": True}


def verify_pilot150(
    vmod,
    br_dir: pathlib.Path,
    *,
    res_json: Optional[pathlib.Path] = None,
    tar_path: Optional[pathlib.Path] = None,
    expected_keys: Optional[Set[Tuple[int, int, str]]] = None,
) -> Dict[str, object]:
    res_json = res_json or (STAGE_DIR / "results" / "pilot_150s_30unseen" / "results_pilot150.json")
    tar_path = tar_path or (STAGE_DIR / "results" / "pilot_150s_30unseen" / "sols_pilot150.tar.gz")
    exp_keys = expected_keys if expected_keys is not None else EXPECTED_PILOT_KEYS

    data = json.loads(res_json.read_text(encoding="utf-8"))
    exp_sol_names = {f"BR{c}_{i}/{arm}.sol" for (c, i, arm) in exp_keys}
    allowed_non_sol = {
        f"BR{c}_{i}/{arm}_stats.json"
        for (c, i, arm) in exp_keys
        if arm in ("ab_as_is", "ab_scaled")
    }
    members = read_strict_sol_tar(
        tar_path,
        allow_subdirs=True,
        expected_sol_names=exp_sol_names,
        allowed_non_sol_names=allowed_non_sol,
    )

    br_cache: Dict[int, Dict[int, object]] = {}
    rows = data.get("instances") or data.get("rows") or []
    seen_logical: Set[Tuple[int, int, str]] = set()
    seen_members: Set[str] = set()
    verified = 0

    for idx, row in enumerate(rows):
        cls_idx = _require_strict_int(row.get("class"), f"pilot row[{idx}].class")
        inst_id = _require_strict_int(row.get("inst_index_1based"), f"pilot row[{idx}].inst_index_1based")
        if cls_idx not in br_cache:
            br_cache[cls_idx] = vmod.load_br_file(br_dir / f"BR{cls_idx}.txt")
        inst = br_cache[cls_idx][inst_id]
        results_obj = row["results"]
        for arm in ("ab_as_is", "ab_scaled", "metasolver"):
            lkey = (cls_idx, inst_id, arm)
            if lkey in seen_logical:
                raise RuntimeError(f"Pilot150 duplicate logical key {lkey}")
            seen_logical.add(lkey)
            sr = results_obj[arm]
            canonical = f"BR{cls_idx}_{inst_id}/{arm}.sol"
            raw_fname = sr.get("sol_filename")
            if raw_fname is not None:
                if not isinstance(raw_fname, str) or raw_fname != canonical:
                    raise RuntimeError(
                        f"Pilot150 non-canonical sol_filename {raw_fname!r} != {canonical!r}"
                    )
            fname = canonical
            if fname not in members:
                raise RuntimeError(f"Pilot150 missing {fname} in tarball")
            if fname in seen_members:
                raise RuntimeError(f"Pilot150 archive member reused: {fname}")
            seen_members.add(fname)
            raw = members[fname]
            got_sha = hashlib.sha256(raw).hexdigest()
            exp_sha = _require_sha256_hex(sr.get("sol_sha256"), f"pilot {fname}.sol_sha256")
            if got_sha != exp_sha:
                raise RuntimeError(f"Pilot150 SHA mismatch on {fname}: {got_sha} != {exp_sha}")
            vres = vmod.verify_solution_safe(inst, raw.decode("utf-8"))
            if not vres.ok:
                raise RuntimeError(f"Pilot150 cleanroom failure on {fname}: {vres.error_code} {vres.error_message}")
            box_fields = [(k, sr[k]) for k in ("boxes", "box_count") if k in sr]
            if not box_fields:
                raise RuntimeError(f"Pilot150 missing required box count field on {fname}")
            for bkey, braw in box_fields:
                exp_boxes = _require_strict_int(braw, f"pilot {fname}.{bkey}")
                if vres.box_count != exp_boxes:
                    raise RuntimeError(f"Pilot150 {bkey} mismatch on {fname}: {vres.box_count} != {exp_boxes}")
            util_fields = [(k, sr[k]) for k in ("util_pct", "utilization_pct") if k in sr]
            if "volume" not in sr and not util_fields:
                raise RuntimeError(f"Pilot150 missing required volume/util field on {fname}")
            if "volume" in sr:
                exp_vol = _require_strict_int(sr["volume"], f"pilot {fname}.volume")
                if vres.packed_volume != exp_vol:
                    raise RuntimeError(f"Pilot150 volume mismatch on {fname}: {vres.packed_volume} != {exp_vol}")
            for ukey, uraw in util_fields:
                exp_util = _require_finite_float(uraw, f"pilot {fname}.{ukey}")
                if abs(vres.utilization_pct - exp_util) > 1e-4:
                    raise RuntimeError(f"Pilot150 {ukey} mismatch on {fname}: {vres.utilization_pct} != {exp_util}")
            verified += 1

    if seen_logical != exp_keys:
        missing = sorted(exp_keys - seen_logical)[:5]
        extra = sorted(seen_logical - exp_keys)[:5]
        raise RuntimeError(f"Pilot150 logical key set mismatch: missing={missing}, extra={extra}")
    if seen_members != set(members.keys()) or verified != len(exp_keys):
        extra_m = sorted(set(members.keys()) - seen_members)[:5]
        raise RuntimeError(f"Pilot150 bijection mismatch: verified={verified}, tar_members={len(members)}, extra={extra_m}")
    return {"suite": "pilot_150s_30unseen", "verified": verified, "all_ok": True}


def verify_studio_confirmatory(
    vmod,
    br_dir: pathlib.Path,
    *,
    res_json: Optional[pathlib.Path] = None,
    tar_path: Optional[pathlib.Path] = None,
    expected_keys: Optional[Set[Tuple[int, int, str]]] = None,
) -> Dict[str, object]:
    sdir = STAGE_DIR / "results" / "studio_150s_150unseen_clean"
    res_json = res_json or (sdir / "results_studio_150s_150unseen_clean.json")
    tar_path = tar_path or (sdir / "sols_studio_150s_150unseen_clean.tar.gz")
    exp_keys = expected_keys if expected_keys is not None else EXPECTED_STUDIO_KEYS

    data = json.loads(res_json.read_text(encoding="utf-8"))
    exp_sol_names = {f"BR{c}_i{i}_{arm}.sol" for (c, i, arm) in exp_keys}
    members = read_strict_sol_tar(
        tar_path,
        allow_subdirs=False,
        expected_sol_names=exp_sol_names,
        allowed_non_sol_names=set(),
    )

    br_cache: Dict[int, Dict[int, object]] = {}
    pairs = data["pairs"]
    seen_logical: Set[Tuple[int, int, str]] = set()
    seen_members: Set[str] = set()
    verified = 0

    for idx, p in enumerate(pairs):
        cls_name = p.get("class")
        if not isinstance(cls_name, str) or not _CLASS_NAME_RE.match(cls_name):
            raise RuntimeError(f"Studio pair[{idx}] noncanonical class name {cls_name!r}")
        cls_idx = int(cls_name[2:])
        inst_id = _require_strict_int(p.get("inst_id"), f"studio pair[{idx}].inst_id")
        if cls_idx not in br_cache:
            br_cache[cls_idx] = vmod.load_br_file(br_dir / f"BR{cls_idx}.txt")
        inst = br_cache[cls_idx][inst_id]
        for arm_key in ("ab_scaled", "metasolver"):
            lkey = (cls_idx, inst_id, arm_key)
            if lkey in seen_logical:
                raise RuntimeError(f"Studio duplicate logical key {lkey}")
            seen_logical.add(lkey)
            vinfo = p["arms"][arm_key]["verify"]
            fname = f"BR{cls_idx}_i{inst_id}_{arm_key}.sol"
            if fname not in members:
                raise RuntimeError(f"Studio clean archive missing {fname}")
            if fname in seen_members:
                raise RuntimeError(f"Studio archive member reused: {fname}")
            seen_members.add(fname)
            raw = members[fname]
            got_sha = hashlib.sha256(raw).hexdigest()
            exp_sha = _require_sha256_hex(vinfo.get("sol_sha256"), f"studio {fname}.sol_sha256")
            if got_sha != exp_sha:
                raise RuntimeError(f"Studio SHA mismatch on {fname}: {got_sha} != {exp_sha}")
            vres = vmod.verify_solution_safe(inst, raw.decode("utf-8"))
            if not vres.ok:
                raise RuntimeError(f"Studio cleanroom failure on {fname}: {vres.error_code} {vres.error_message}")
            exp_boxes = _require_strict_int(vinfo.get("n_boxes"), f"studio {fname}.n_boxes")
            if vres.box_count != exp_boxes:
                raise RuntimeError(f"Studio box_count mismatch on {fname}: {vres.box_count} != {exp_boxes}")
            exp_util = _require_finite_float(vinfo.get("util_pct"), f"studio {fname}.util_pct")
            if abs(vres.utilization_pct - exp_util) > 1e-4:
                raise RuntimeError(f"Studio util_pct mismatch on {fname}: {vres.utilization_pct} != {exp_util}")
            verified += 1

    if seen_logical != exp_keys:
        missing = sorted(exp_keys - seen_logical)[:5]
        extra = sorted(seen_logical - exp_keys)[:5]
        raise RuntimeError(f"Studio logical key set mismatch: missing={missing}, extra={extra}")
    if seen_members != set(members.keys()) or verified != len(exp_keys):
        extra_m = sorted(set(members.keys()) - seen_members)[:5]
        raise RuntimeError(f"Studio bijection mismatch: verified={verified}, tar_members={len(members)}, extra={extra_m}")
    return {"suite": "studio_150s_unseen_clean", "verified": verified, "all_ok": True}


def verify_offbr_cell(
    vmod,
    cell: str,
    inst_map: Dict[int, object],
    rdata: Dict[str, object],
    tpath: pathlib.Path,
    expected_ids: Optional[Set[int]] = None,
) -> int:
    exp_ids = expected_ids if expected_ids is not None else set(range(1, 26))
    exp_sol_names = {f"{cell}_i{i:02d}_{tag}.sol" for i in exp_ids for tag in ("ab", "meta")}
    members = read_strict_sol_tar(
        tpath,
        allow_subdirs=False,
        expected_sol_names=exp_sol_names,
        allowed_non_sol_names=set(),
    )
    rows = rdata["rows"]
    seen_logical: Set[Tuple[int, str]] = set()
    seen_cell: Set[str] = set()
    verified = 0
    for idx, row in enumerate(rows):
        inst_id = _require_strict_int(row.get("inst_id"), f"offbr {cell} row[{idx}].inst_id")
        inst = inst_map[inst_id]
        for arm_key, short_tag in (("clp_neon_ab", "ab"), ("metasolver", "meta")):
            lkey = (inst_id, arm_key)
            if lkey in seen_logical:
                raise RuntimeError(f"Off-BR duplicate logical key {cell}:{lkey}")
            seen_logical.add(lkey)
            vinfo = row["results"][arm_key]["verify"]
            fname = f"{cell}_i{inst_id:02d}_{short_tag}.sol"
            if fname not in members:
                raise RuntimeError(f"Off-BR missing canonical member {fname} in {tpath.name}")
            if fname in seen_cell:
                raise RuntimeError(f"Off-BR archive member reused: {fname}")
            seen_cell.add(fname)
            raw = members[fname]
            got_sha = hashlib.sha256(raw).hexdigest()
            exp_sha = _require_sha256_hex(vinfo.get("sol_sha256"), f"offbr {fname}.sol_sha256")
            if got_sha != exp_sha:
                raise RuntimeError(f"Off-BR SHA mismatch on {fname}: {got_sha} != {exp_sha}")
            vres = vmod.verify_solution_safe(inst, raw.decode("utf-8"))
            if not vres.ok:
                raise RuntimeError(f"Off-BR cleanroom failure on {fname}: {vres.error_code} {vres.error_message}")
            exp_boxes = _require_strict_int(vinfo.get("n_boxes"), f"offbr {fname}.n_boxes")
            if vres.box_count != exp_boxes:
                raise RuntimeError(f"Off-BR box_count mismatch on {fname}: {vres.box_count} != {exp_boxes}")
            exp_util = _require_finite_float(vinfo.get("util_pct"), f"offbr {fname}.util_pct")
            if abs(vres.utilization_pct - exp_util) > 1e-4:
                raise RuntimeError(f"Off-BR util_pct mismatch on {fname}: {vres.utilization_pct} != {exp_util}")
            verified += 1
    exp_logical = {(i, a) for i in exp_ids for a in ("clp_neon_ab", "metasolver")}
    if seen_logical != exp_logical:
        raise RuntimeError(f"Off-BR logical key set mismatch in {cell}")
    if seen_cell != set(members.keys()) or verified != len(exp_logical):
        extra_m = sorted(set(members.keys()) - seen_cell)[:5]
        raise RuntimeError(f"Off-BR extra/missing members in {cell}: seen={len(seen_cell)}, total={len(members)}, extra={extra_m}")
    return verified


def verify_offbr_pallet(vmod) -> Dict[str, object]:
    odir = STAGE_DIR / "results" / "off_br_pallet_exam"
    ddir = odir / "data"
    verified = 0
    for cell in OFFBR_CELLS:
        inst_map = vmod.load_br_file(ddir / f"{cell}.txt")
        rdata = json.loads((odir / f"results_{cell}.json").read_text(encoding="utf-8"))
        tpath = odir / f"sols_{cell}.tar.gz"
        verified += verify_offbr_cell(vmod, cell, inst_map, rdata, tpath)
    if verified != 700:
        raise RuntimeError(f"Expected 700 verified Off-BR/EUR-pallet certificates, got {verified}")
    return {"suite": "off_br_pallet_exam", "verified": verified, "all_ok": True}


def _write_tar(
    path: pathlib.Path,
    entries: List[Tuple[str, bytes]],
    *,
    extra_tarinfos: Optional[List[tarfile.TarInfo]] = None,
) -> None:
    with tarfile.open(path, "w:gz") as tf:
        for name, data in entries:
            ti = tarfile.TarInfo(name=name)
            ti.size = len(data)
            tf.addfile(ti, io.BytesIO(data))
        for ti in (extra_tarinfos or []):
            tf.addfile(ti)


def _expect_reject(fn, desc: str, *, match_substring: Optional[str] = None) -> None:
    try:
        fn()
    except RuntimeError as exc:
        if match_substring is not None and match_substring.lower() not in str(exc).lower():
            raise AssertionError(
                f"Negative control '{desc}' failed for wrong reason: {exc!r} (expected substring {match_substring!r})"
            ) from exc
        return
    raise AssertionError(f"Negative control was NOT rejected: {desc}")


def run_reader_self_test(vmod) -> None:
    """Exercise positive + negative strict-identity controls across all four suite readers."""
    inst_txt = "1\n1 1\n10 10 10\n2\n1 5 1 5 1 5 1 2\n2 4 1 4 1 4 1 2\n"
    sol_a = b"BOX 1 0 0 0 5 5 5\n"
    sol_b = b"BOX 2 0 0 0 4 4 4\n"
    sha_a = hashlib.sha256(sol_a).hexdigest()
    sha_b = hashlib.sha256(sol_b).hexdigest()
    util_a = 100.0 * 125 / 1000.0
    util_b = 100.0 * 64 / 1000.0

    with tempfile.TemporaryDirectory(prefix="verify_evidence_selftest_") as td:
        tmp = pathlib.Path(td)
        (tmp / "BR0.txt").write_text(inst_txt, encoding="utf-8")
        (tmp / "BR1.txt").write_text(inst_txt, encoding="utf-8")
        inst_map = vmod.load_br_file(tmp / "BR1.txt")

        pos_count = 0

        def _check_pos(got: int, expected: int, desc: str) -> None:
            nonlocal pos_count
            if got != expected:
                raise RuntimeError(f"Self-test positive control failed ({desc}): got {got}, expected {expected}")
            pos_count += 1

        # --- Positive 1: Off-BR reader ---
        ok_tar = tmp / "ok.tar.gz"
        _write_tar(ok_tar, [("TEST_K4_i01_ab.sol", sol_a), ("TEST_K4_i01_meta.sol", sol_b)])
        rdata = {
            "rows": [
                {
                    "inst_id": 1,
                    "results": {
                        "clp_neon_ab": {"verify": {"sol_sha256": sha_a, "n_boxes": 1, "util_pct": util_a}},
                        "metasolver": {"verify": {"sol_sha256": sha_b, "n_boxes": 1, "util_pct": util_b}},
                    },
                }
            ]
        }
        _check_pos(verify_offbr_cell(vmod, "TEST_K4", inst_map, rdata, ok_tar, expected_ids={1}), 2, "Off-BR")

        # --- Positive 2: Studio-150 reader ---
        studio_tar = tmp / "studio_ok.tar.gz"
        _write_tar(studio_tar, [("BR1_i1_ab_scaled.sol", sol_a), ("BR1_i1_metasolver.sol", sol_b)])
        studio_json = tmp / "studio_ok.json"
        studio_json.write_text(
            json.dumps(
                {
                    "pairs": [
                        {
                            "class": "BR1",
                            "inst_id": 1,
                            "arms": {
                                "ab_scaled": {"verify": {"sol_sha256": sha_a, "n_boxes": 1, "util_pct": util_a}},
                                "metasolver": {"verify": {"sol_sha256": sha_b, "n_boxes": 1, "util_pct": util_b}},
                            },
                        }
                    ]
                }
            ),
            encoding="utf-8",
        )
        _check_pos(
            verify_studio_confirmatory(
                vmod, tmp, res_json=studio_json, tar_path=studio_tar, expected_keys={(1, 1, "ab_scaled"), (1, 1, "metasolver")}
            )["verified"],
            2,
            "Studio-150",
        )

        # --- Positive 3: Pilot-150 reader (with legitimate companion stats JSON) ---
        pilot_tar = tmp / "pilot_ok.tar.gz"
        _write_tar(
            pilot_tar,
            [
                ("BR1_1/ab_as_is.sol", sol_a),
                ("BR1_1/ab_as_is_stats.json", b"{}"),
                ("BR1_1/ab_scaled.sol", sol_a),
                ("BR1_1/ab_scaled_stats.json", b"{}"),
                ("BR1_1/metasolver.sol", sol_b),
            ],
        )
        pilot_json = tmp / "pilot_ok.json"
        pilot_json.write_text(
            json.dumps(
                {
                    "instances": [
                        {
                            "class": 1,
                            "inst_index_1based": 1,
                            "results": {
                                "ab_as_is": {"sol_sha256": sha_a, "box_count": 1, "volume": 125, "utilization_pct": util_a},
                                "ab_scaled": {"sol_sha256": sha_a, "box_count": 1, "volume": 125, "utilization_pct": util_a},
                                "metasolver": {"sol_sha256": sha_b, "box_count": 1, "volume": 64, "utilization_pct": util_b},
                            },
                        }
                    ]
                }
            ),
            encoding="utf-8",
        )
        _check_pos(
            verify_pilot150(
                vmod,
                tmp,
                res_json=pilot_json,
                tar_path=pilot_tar,
                expected_keys={(1, 1, "ab_as_is"), (1, 1, "ab_scaled"), (1, 1, "metasolver")},
            )["verified"],
            3,
            "Pilot-150",
        )

        # --- Positive 4: Full-1600 reader (2 classes BR0 + BR1 with per-class tarballs) ---
        full_tar0 = tmp / "sols_BR0.tar.gz"
        full_tar1 = tmp / "sols_BR1.tar.gz"
        _write_tar(
            full_tar0,
            [
                ("BR0_1/clp_neon_ab.sol", sol_a),
                ("BR0_1/clp_neon_ab_stats.json", b"{}"),
                ("BR0_1/metasolver.sol", sol_b),
            ],
        )
        _write_tar(
            full_tar1,
            [
                ("BR1_1/clp_neon_ab.sol", sol_a),
                ("BR1_1/clp_neon_ab_stats.json", b"{}"),
                ("BR1_1/metasolver.sol", sol_b),
            ],
        )
        full_payload = {
            "mode": "paired",
            "time_limits_sec": [30.0],
            "instances": [
                {
                    "class": c,
                    "inst_index_1based": 1,
                    "budget_sec": 30.0,
                    "results": {
                        "clp_neon_ab": {
                            "sol_filename": f"BR{c}_1/clp_neon_ab.sol",
                            "sol_sha256": sha_a,
                            "boxes": 1,
                            "box_count": 1,
                            "volume": 125,
                            "utilization_pct": util_a,
                        },
                        "metasolver": {
                            "sol_filename": f"BR{c}_1/metasolver.sol",
                            "sol_sha256": sha_b,
                            "boxes": 1,
                            "box_count": 1,
                            "volume": 64,
                            "utilization_pct": util_b,
                        },
                    },
                }
                for c in (0, 1)
            ],
        }
        full_json = tmp / "full_ok.json"
        full_json.write_text(json.dumps(full_payload), encoding="utf-8")
        _check_pos(
            verify_full1600(
                vmod,
                tmp,
                merged_json=full_json,
                tars_by_class={0: full_tar0, 1: full_tar1},
                expected_classes=(0, 1),
                expected_inst_ids=(1,),
            )["verified"],
            4,
            "Full-1600",
        )

        neg_count = 0

        def _check_neg(fn, desc: str, *, match_substring: Optional[str] = None) -> None:
            nonlocal neg_count
            _expect_reject(fn, desc, match_substring=match_substring)
            neg_count += 1

        # --- Negative 1: duplicate physical member in tarball ---
        dup_tar = tmp / "dup.tar.gz"
        _write_tar(dup_tar, [("TEST_K4_i01_ab.sol", sol_a), ("TEST_K4_i01_ab.sol", sol_a), ("TEST_K4_i01_meta.sol", sol_b)])
        _check_neg(lambda: verify_offbr_cell(vmod, "TEST_K4", inst_map, rdata, dup_tar, expected_ids={1}), "duplicate physical member")

        # --- Negative 2: extra unexpected .sol member in tarball ---
        extra_tar = tmp / "extra.tar.gz"
        _write_tar(extra_tar, [("TEST_K4_i01_ab.sol", sol_a), ("TEST_K4_i01_meta.sol", sol_b), ("EXTRA.sol", sol_a)])
        _check_neg(lambda: verify_offbr_cell(vmod, "TEST_K4", inst_map, rdata, extra_tar, expected_ids={1}), "extra .sol member")

        # --- Negative 3: missing member ---
        miss_tar = tmp / "miss.tar.gz"
        _write_tar(miss_tar, [("TEST_K4_i01_ab.sol", sol_a)])
        _check_neg(lambda: verify_offbr_cell(vmod, "TEST_K4", inst_map, rdata, miss_tar, expected_ids={1}), "missing member")

        # --- Negative 4: swapped valid members between arms (hash mismatch) ---
        swap_tar = tmp / "swap.tar.gz"
        _write_tar(swap_tar, [("TEST_K4_i01_ab.sol", sol_b), ("TEST_K4_i01_meta.sol", sol_a)])
        _check_neg(lambda: verify_offbr_cell(vmod, "TEST_K4", inst_map, rdata, swap_tar, expected_ids={1}), "swapped members")

        # --- Negative 5: unexpected filename with valid sha (rejects hash-fallback bypass) ---
        rename_tar = tmp / "rename.tar.gz"
        _write_tar(rename_tar, [("WRONG_NAME.sol", sol_a), ("TEST_K4_i01_meta.sol", sol_b)])
        _check_neg(lambda: verify_offbr_cell(vmod, "TEST_K4", inst_map, rdata, rename_tar, expected_ids={1}), "renamed member")

        # --- Negative 6: duplicate logical row masking missing instance (tarball has all 4 expected members) ---
        dup_row_tar = tmp / "dup_row_full.tar.gz"
        _write_tar(
            dup_row_tar,
            [
                ("TEST_K4_i01_ab.sol", sol_a),
                ("TEST_K4_i01_meta.sol", sol_b),
                ("TEST_K4_i02_ab.sol", sol_a),
                ("TEST_K4_i02_meta.sol", sol_b),
            ],
        )
        inst_map_2 = {1: inst_map[1], 2: inst_map[1]}
        dup_row_data = {"rows": [rdata["rows"][0], rdata["rows"][0]]}
        _check_neg(
            lambda: verify_offbr_cell(vmod, "TEST_K4", inst_map_2, dup_row_data, dup_row_tar, expected_ids={1, 2}),
            "duplicate logical row",
            match_substring="duplicate",
        )

        # --- Negative 7: nested path in flat tarball ---
        nested_tar = tmp / "nested.tar.gz"
        _write_tar(nested_tar, [("sub/TEST_K4_i01_ab.sol", sol_a), ("TEST_K4_i01_meta.sol", sol_b)])
        _check_neg(lambda: verify_offbr_cell(vmod, "TEST_K4", inst_map, rdata, nested_tar, expected_ids={1}), "nested path in flat tarball")

        # --- Negative 8: noncanonical leading './' path in Off-BR flat tarball ---
        dotslash_offbr = tmp / "dotslash_offbr.tar.gz"
        _write_tar(dotslash_offbr, [("./TEST_K4_i01_ab.sol", sol_a), ("TEST_K4_i01_meta.sol", sol_b)])
        _check_neg(lambda: verify_offbr_cell(vmod, "TEST_K4", inst_map, rdata, dotslash_offbr, expected_ids={1}), "Off-BR leading ./ path")

        # --- Negative 9: non-regular tar entry (symlink bearing a .sol name) ---
        symlink_info = tarfile.TarInfo(name="TEST_K4_i01_ab.sol")
        symlink_info.type = tarfile.SYMTYPE
        symlink_info.linkname = "TEST_K4_i01_meta.sol"
        sym_tar = tmp / "symlink.tar.gz"
        _write_tar(sym_tar, [("TEST_K4_i01_ab.sol", sol_a), ("TEST_K4_i01_meta.sol", sol_b)], extra_tarinfos=[symlink_info])
        _check_neg(lambda: verify_offbr_cell(vmod, "TEST_K4", inst_map, rdata, sym_tar, expected_ids={1}), "non-regular symlink member")

        # --- Negative 10-11: non-integral box count & non-finite utilization percentage ---
        bad_int_data = {
            "rows": [
                {
                    "inst_id": 1,
                    "results": {
                        "clp_neon_ab": {"verify": {"sol_sha256": sha_a, "n_boxes": 1.0, "util_pct": util_a}},
                        "metasolver": {"verify": {"sol_sha256": sha_b, "n_boxes": 1, "util_pct": util_b}},
                    },
                }
            ]
        }
        _check_neg(lambda: verify_offbr_cell(vmod, "TEST_K4", inst_map, bad_int_data, ok_tar, expected_ids={1}), "non-integral box count")
        bad_nan_data = {
            "rows": [
                {
                    "inst_id": 1,
                    "results": {
                        "clp_neon_ab": {"verify": {"sol_sha256": sha_a, "n_boxes": 1, "util_pct": float("nan")}},
                        "metasolver": {"verify": {"sol_sha256": sha_b, "n_boxes": 1, "util_pct": util_b}},
                    },
                }
            ]
        }
        _check_neg(lambda: verify_offbr_cell(vmod, "TEST_K4", inst_map, bad_nan_data, ok_tar, expected_ids={1}), "non-finite util_pct")

        # --- Negative 12: Studio-150 noncanonical leading './' path ---
        studio_dot = tmp / "studio_dot.tar.gz"
        _write_tar(studio_dot, [("./BR1_i1_ab_scaled.sol", sol_a), ("BR1_i1_metasolver.sol", sol_b)])
        _check_neg(
            lambda: verify_studio_confirmatory(
                vmod, tmp, res_json=studio_json, tar_path=studio_dot, expected_keys={(1, 1, "ab_scaled"), (1, 1, "metasolver")}
            ),
            "Studio leading ./ path",
        )

        # --- Negative 13-14: Pilot-150 noncanonical './' and zero-padded member paths ---
        pilot_dot = tmp / "pilot_dot.tar.gz"
        _write_tar(pilot_dot, [("./BR1_1/ab_as_is.sol", sol_a), ("BR1_1/ab_scaled.sol", sol_a), ("BR1_1/metasolver.sol", sol_b)])
        _check_neg(
            lambda: verify_pilot150(
                vmod, tmp, res_json=pilot_json, tar_path=pilot_dot, expected_keys={(1, 1, "ab_as_is"), (1, 1, "ab_scaled"), (1, 1, "metasolver")}
            ),
            "Pilot leading ./ path",
        )
        pilot_zpad = tmp / "pilot_zpad.tar.gz"
        _write_tar(pilot_zpad, [("BR1_01/ab_as_is.sol", sol_a), ("BR1_1/ab_scaled.sol", sol_a), ("BR1_1/metasolver.sol", sol_b)])
        _check_neg(
            lambda: verify_pilot150(
                vmod, tmp, res_json=pilot_json, tar_path=pilot_zpad, expected_keys={(1, 1, "ab_as_is"), (1, 1, "ab_scaled"), (1, 1, "metasolver")}
            ),
            "Pilot zero-padded path",
        )

        # --- Negative 15: Full-1600 wrong-class archive placement (swapped between sols_BR0 and sols_BR1) ---
        wrong_tar0 = tmp / "wrong_BR0.tar.gz"
        wrong_tar1 = tmp / "wrong_BR1.tar.gz"
        _write_tar(wrong_tar0, [("BR1_1/clp_neon_ab.sol", sol_a), ("BR0_1/metasolver.sol", sol_b)])
        _write_tar(wrong_tar1, [("BR0_1/clp_neon_ab.sol", sol_a), ("BR1_1/metasolver.sol", sol_b)])
        _check_neg(
            lambda: verify_full1600(
                vmod,
                tmp,
                merged_json=full_json,
                tars_by_class={0: wrong_tar0, 1: wrong_tar1},
                expected_classes=(0, 1),
                expected_inst_ids=(1,),
            ),
            "Full-1600 wrong-class archive placement",
        )

        # --- Negative 16-18: Full-1600 noncanonical './' path, unexpected non-.sol file, and wrong budget ---
        full_dot0 = tmp / "full_dot0.tar.gz"
        _write_tar(full_dot0, [("./BR0_1/clp_neon_ab.sol", sol_a), ("BR0_1/metasolver.sol", sol_b)])
        _check_neg(
            lambda: verify_full1600(
                vmod,
                tmp,
                merged_json=full_json,
                tars_by_class={0: full_dot0, 1: full_tar1},
                expected_classes=(0, 1),
                expected_inst_ids=(1,),
            ),
            "Full-1600 leading ./ path",
        )
        full_extra0 = tmp / "full_extra0.tar.gz"
        _write_tar(full_extra0, [("BR0_1/clp_neon_ab.sol", sol_a), ("BR0_1/metasolver.sol", sol_b), ("BR0_1/extra.txt", b"x")])
        _check_neg(
            lambda: verify_full1600(
                vmod,
                tmp,
                merged_json=full_json,
                tars_by_class={0: full_extra0, 1: full_tar1},
                expected_classes=(0, 1),
                expected_inst_ids=(1,),
            ),
            "Full-1600 unexpected non-.sol file",
        )
        bad_budget_json = tmp / "full_bad_budget.json"
        bad_budget_payload = json.loads(json.dumps(full_payload))
        bad_budget_payload["instances"][0]["budget_sec"] = 150.0
        bad_budget_json.write_text(json.dumps(bad_budget_payload), encoding="utf-8")
        _check_neg(
            lambda: verify_full1600(
                vmod,
                tmp,
                merged_json=bad_budget_json,
                tars_by_class={0: full_tar0, 1: full_tar1},
                expected_classes=(0, 1),
                expected_inst_ids=(1,),
            ),
            "Full-1600 wrong row budget_sec",
        )

        # --- Negative 19-20: Pilot-150 conflicting alias box_count & non-finite alias utilization_pct ---
        pilot_alias_box = tmp / "pilot_alias_box.json"
        pilot_alias_box.write_text(
            json.dumps(
                {
                    "instances": [
                        {
                            "class": 1,
                            "inst_index_1based": 1,
                            "results": {
                                "ab_as_is": {"sol_sha256": sha_a, "boxes": 1, "box_count": 2, "volume": 125, "utilization_pct": util_a},
                                "ab_scaled": {"sol_sha256": sha_a, "box_count": 1, "volume": 125, "utilization_pct": util_a},
                                "metasolver": {"sol_sha256": sha_b, "box_count": 1, "volume": 64, "utilization_pct": util_b},
                            },
                        }
                    ]
                }
            ),
            encoding="utf-8",
        )
        _check_neg(
            lambda: verify_pilot150(
                vmod,
                tmp,
                res_json=pilot_alias_box,
                tar_path=pilot_tar,
                expected_keys={(1, 1, "ab_as_is"), (1, 1, "ab_scaled"), (1, 1, "metasolver")},
            ),
            "Pilot conflicting boxes vs box_count alias",
            match_substring="box_count",
        )
        pilot_alias_util = tmp / "pilot_alias_util.json"
        pilot_alias_util.write_text(
            json.dumps(
                {
                    "instances": [
                        {
                            "class": 1,
                            "inst_index_1based": 1,
                            "results": {
                                "ab_as_is": {"sol_sha256": sha_a, "box_count": 1, "volume": 125, "util_pct": util_a, "utilization_pct": float("nan")},
                                "ab_scaled": {"sol_sha256": sha_a, "box_count": 1, "volume": 125, "utilization_pct": util_a},
                                "metasolver": {"sol_sha256": sha_b, "box_count": 1, "volume": 64, "utilization_pct": util_b},
                            },
                        }
                    ]
                }
            ),
            encoding="utf-8",
        )
        _check_neg(
            lambda: verify_pilot150(
                vmod,
                tmp,
                res_json=pilot_alias_util,
                tar_path=pilot_tar,
                expected_keys={(1, 1, "ab_as_is"), (1, 1, "ab_scaled"), (1, 1, "metasolver")},
            ),
            "Pilot non-finite utilization_pct alias",
            match_substring="utilization_pct",
        )

        # --- Negative 21-22: Pilot-150 explicit null alias box_count & explicit null alias utilization_pct ---
        pilot_null_box = tmp / "pilot_null_box.json"
        pilot_null_box.write_text(
            json.dumps(
                {
                    "instances": [
                        {
                            "class": 1,
                            "inst_index_1based": 1,
                            "results": {
                                "ab_as_is": {"sol_sha256": sha_a, "boxes": 1, "box_count": None, "volume": 125, "utilization_pct": util_a},
                                "ab_scaled": {"sol_sha256": sha_a, "box_count": 1, "volume": 125, "utilization_pct": util_a},
                                "metasolver": {"sol_sha256": sha_b, "box_count": 1, "volume": 64, "utilization_pct": util_b},
                            },
                        }
                    ]
                }
            ),
            encoding="utf-8",
        )
        _check_neg(
            lambda: verify_pilot150(
                vmod,
                tmp,
                res_json=pilot_null_box,
                tar_path=pilot_tar,
                expected_keys={(1, 1, "ab_as_is"), (1, 1, "ab_scaled"), (1, 1, "metasolver")},
            ),
            "Pilot explicit null box_count alias",
            match_substring="box_count",
        )
        pilot_null_util = tmp / "pilot_null_util.json"
        pilot_null_util.write_text(
            json.dumps(
                {
                    "instances": [
                        {
                            "class": 1,
                            "inst_index_1based": 1,
                            "results": {
                                "ab_as_is": {"sol_sha256": sha_a, "box_count": 1, "volume": 125, "util_pct": util_a, "utilization_pct": None},
                                "ab_scaled": {"sol_sha256": sha_a, "box_count": 1, "volume": 125, "utilization_pct": util_a},
                                "metasolver": {"sol_sha256": sha_b, "box_count": 1, "volume": 64, "utilization_pct": util_b},
                            },
                        }
                    ]
                }
            ),
            encoding="utf-8",
        )
        _check_neg(
            lambda: verify_pilot150(
                vmod,
                tmp,
                res_json=pilot_null_util,
                tar_path=pilot_tar,
                expected_keys={(1, 1, "ab_as_is"), (1, 1, "ab_scaled"), (1, 1, "metasolver")},
            ),
            "Pilot explicit null utilization_pct alias",
            match_substring="utilization_pct",
        )

    if pos_count != 4:
        raise RuntimeError(f"Expected 4 positive controls, ran {pos_count}")
    if neg_count != 22:
        raise RuntimeError(f"Expected 22 negative controls, ran {neg_count}")
    print(
        f"[PASS] verify_evidence.py --self-test: {pos_count}/{pos_count} positive + {neg_count}/{neg_count} negative strict-identity controls PASSED."
    )


def main() -> int:
    ap = argparse.ArgumentParser(description="Replay cleanroom verification across all bundled 3D-CLP evidence suites.")
    ap.add_argument(
        "--br-dir",
        type=pathlib.Path,
        default=STAGE_DIR.parent / "data" / "BR",
        help="Path to public Bischoff-Ratcliff BR0.txt..BR15.txt directory (default: ../data/BR)",
    )
    ap.add_argument(
        "--self-test",
        action="store_true",
        help="Run built-in positive + negative strict-identity archive controls across all 4 suites and exit",
    )
    args = ap.parse_args()

    vmod = load_cleanroom_module()
    if args.self_test:
        run_reader_self_test(vmod)
        return 0

    verify_br_inputs(args.br_dir)

    reports: List[Dict[str, object]] = []

    print("[EVIDENCE] Replaying Off-BR + EUR-Pallet 350-pair suite (700 .sol certificates, bundled data)...")
    rep_offbr = verify_offbr_pallet(vmod)
    reports.append(rep_offbr)
    print(f"  [PASS] {rep_offbr['suite']}: {rep_offbr['verified']}/700 strict 1-to-1 bijection + 100%-support replay")

    print(f"[EVIDENCE] Replaying BR0-BR15 suites against {args.br_dir} (all 16 BR SHA-256 digests verified)...")
    rep_1600 = verify_full1600(vmod, args.br_dir)
    reports.append(rep_1600)
    print(f"  [PASS] {rep_1600['suite']}: {rep_1600['verified']}/3200 strict 1-to-1 bijection + 100%-support replay")

    rep_p150 = verify_pilot150(vmod, args.br_dir)
    reports.append(rep_p150)
    print(f"  [PASS] {rep_p150['suite']}: {rep_p150['verified']}/90 strict 1-to-1 bijection + 100%-support replay")

    rep_s150 = verify_studio_confirmatory(vmod, args.br_dir)
    reports.append(rep_s150)
    print(f"  [PASS] {rep_s150['suite']}: {rep_s150['verified']}/300 strict 1-to-1 bijection + 100%-support replay")

    tot = sum(int(r["verified"]) for r in reports)
    if tot != 4290:
        raise RuntimeError(f"Expected exactly 4290 verified certificates, got {tot}")
    print(f"[EVIDENCE] ALL REPLAYED SUITES PASSED ({tot} certificates verified).")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
