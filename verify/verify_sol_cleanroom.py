#!/usr/bin/env python3
"""Zero-shared-code independent Python verifier for C1 100% full-support 3D-CLP .sol files.

Checks all 6 mathematical invariants using exact integer arithmetic (zero float rounding
in feasibility checks):
  1. Container bounds: 0 <= x, y, z and x+dx <= L, y+dy <= W, z+dz <= H; dx, dy, dz > 0.
  2. Exact box counts per type: every placed type_id exists in the instance and total placed
     count for each type_id <= available qty.
  3. Valid C1 orientation per BR r_x/r_y/r_z flags: (dx, dy, dz) must be a permutation of
     (d1, d2, d3) whose vertical (Z) dimension has flag == 1.
  4. Zero 3D overlap: strict pairwise disjointness of open interiors of all placed boxes.
  5. Exact 100% bottom-face support: every box either rests on the floor (z == 0) OR has
     100% of its bottom-face area (dx * dy) covered by top faces (b.z + b.dz == z) of
     other boxes, computed via exact integer 2D rectangle-union area.
  6. Exact volume & utilization recomputation: exact integer sum(dx*dy*dz) and exact
     100.0 * packed_vol / (L*W*H) to 6 decimals, cross-checked against header fields.

CLI modes:
  - Self-test with negative tamper controls:
      python3 verify_sol_cleanroom.py --self-test
  - Single solution verification:
      python3 verify_sol_cleanroom.py --br-file BR1.txt --inst 21 --sol BR1_21.sol
  - Directory verification (files named BR<c>_<i>.sol or <dir>/BR<c>_<i>/<solver>.sol):
      python3 verify_sol_cleanroom.py --br-dir data/BR --sol-dir screen20_sols
  - Tarball verification (archive containing BR<c>_<i>/*.sol or BR<c>_<i>.sol):
      python3 verify_sol_cleanroom.py --br-dir data/BR --tarball sols_BR1.tar.gz
  - Strict 1-to-1 bijection verification (results JSON vs .sol tarball(s)):
      python3 verify_sol_cleanroom.py --br-dir data/BR --verify-bijection results_BR1.json sols_BR1.tar.gz
"""
from __future__ import annotations

import argparse
import hashlib
import io
import itertools
import json
import re
import sys
import tarfile
import tempfile
from collections import Counter, defaultdict
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, Iterable, List, Optional, Sequence, Set, Tuple


class VerificationError(Exception):
    """Raised when a .sol certificate fails any structural or geometric invariant."""

    def __init__(self, code: str, message: str) -> None:
        self.code = code
        self.message = message
        super().__init__(f"[{code}] {message}")


@dataclass(frozen=True)
class BoxTypeSpec:
    type_id: int
    dims: Tuple[int, int, int]
    vert_flags: Tuple[int, int, int]
    qty: int
    allowed_orientations: frozenset


@dataclass(frozen=True)
class BRInstance:
    inst_id: int
    seed: int
    container: Tuple[int, int, int]  # (L, W, H)
    box_types: Dict[int, BoxTypeSpec]

    @property
    def container_volume(self) -> int:
        L, W, H = self.container
        return L * W * H


@dataclass(frozen=True)
class PlacedBox:
    line_no: int
    type_id: int
    x: int
    y: int
    z: int
    dx: int
    dy: int
    dz: int

    @property
    def x2(self) -> int:
        return self.x + self.dx

    @property
    def y2(self) -> int:
        return self.y + self.dy

    @property
    def z2(self) -> int:
        return self.z + self.dz

    @property
    def volume(self) -> int:
        return self.dx * self.dy * self.dz


@dataclass(frozen=True)
class VerificationResult:
    ok: bool
    inst_id: int
    box_count: int
    packed_volume: int
    container_volume: int
    utilization_pct: float
    error_code: Optional[str] = None
    error_message: Optional[str] = None


def compute_allowed_orientations(
    dims: Tuple[int, int, int], vert_flags: Tuple[int, int, int]
) -> frozenset:
    """Return all distinct (dx, dy, dz) allowed by BR C1 vertical orientation flags.

    A permutation (p0, p1, p2) of (0, 1, 2) is valid iff vert_flags[p2] == 1.
    """
    allowed: Set[Tuple[int, int, int]] = set()
    for p0, p1, p2 in itertools.permutations((0, 1, 2)):
        if vert_flags[p2] == 1:
            allowed.add((dims[p0], dims[p1], dims[p2]))
    return frozenset(allowed)


def parse_br_text(text: str, source_name: str = "<string>") -> Dict[int, BRInstance]:
    """Parse a Bischoff-Ratcliff / Davies-Bischoff BR*.txt file into {inst_id: BRInstance}."""
    tokens = text.split()
    if not tokens:
        raise ValueError(f"Empty BR file: {source_name}")
    pos = 0
    n_tokens = len(tokens)

    def next_int(label: str) -> int:
        nonlocal pos
        if pos >= n_tokens:
            raise ValueError(f"Unexpected EOF in {source_name} while reading {label}")
        tok = tokens[pos]
        pos += 1
        try:
            return int(tok)
        except ValueError as exc:
            raise ValueError(f"Non-integer token {tok!r} for {label} in {source_name}") from exc

    n_instances = next_int("num_instances")
    if n_instances <= 0:
        raise ValueError(f"Invalid instance count {n_instances} in {source_name}")

    result: Dict[int, BRInstance] = {}
    for _ in range(n_instances):
        inst_id = next_int("inst_id")
        seed = next_int("seed")
        L = next_int("container_L")
        W = next_int("container_W")
        H = next_int("container_H")
        if L <= 0 or W <= 0 or H <= 0:
            raise ValueError(f"Non-positive container dims {(L, W, H)} in {source_name}#{inst_id}")
        n_types = next_int("num_box_types")
        if n_types <= 0:
            raise ValueError(f"Non-positive box type count {n_types} in {source_name}#{inst_id}")

        btypes: Dict[int, BoxTypeSpec] = {}
        for _ in range(n_types):
            tid = next_int("type_id")
            d1 = next_int("d1")
            r1 = next_int("r1")
            d2 = next_int("d2")
            r2 = next_int("r2")
            d3 = next_int("d3")
            r3 = next_int("r3")
            qty = next_int("qty")
            if d1 <= 0 or d2 <= 0 or d3 <= 0:
                raise ValueError(f"Non-positive box dims {(d1, d2, d3)} in {source_name}#{inst_id} type {tid}")
            if r1 not in (0, 1) or r2 not in (0, 1) or r3 not in (0, 1):
                raise ValueError(f"Invalid rotation flags {(r1, r2, r3)} in {source_name}#{inst_id} type {tid}")
            if qty < 0:
                raise ValueError(f"Negative qty {qty} in {source_name}#{inst_id} type {tid}")
            if tid in btypes:
                raise ValueError(f"Duplicate box type {tid} in {source_name}#{inst_id}")
            dims = (d1, d2, d3)
            flags = (r1, r2, r3)
            btypes[tid] = BoxTypeSpec(
                type_id=tid,
                dims=dims,
                vert_flags=flags,
                qty=qty,
                allowed_orientations=compute_allowed_orientations(dims, flags),
            )

        if inst_id in result:
            raise ValueError(f"Duplicate instance id {inst_id} in {source_name}")
        result[inst_id] = BRInstance(
            inst_id=inst_id,
            seed=seed,
            container=(L, W, H),
            box_types=btypes,
        )

    if pos != n_tokens:
        raise ValueError(f"Trailing {n_tokens - pos} tokens in {source_name}")
    return result


def load_br_file(path: Path) -> Dict[int, BRInstance]:
    return parse_br_text(path.read_text(encoding="utf-8"), str(path))


def exact_rect_union_area(rects: Sequence[Tuple[int, int, int, int]]) -> int:
    """Compute exact integer area of the union of 2D axis-aligned rectangles (x1, y1, x2, y2).

    Uses a vertical sweep-line over sorted X events with exact integer interval merging on Y.
    Zero floating-point operations; handles overlapping or abutting rectangles cleanly.
    """
    if not rects:
        return 0
    if len(rects) == 1:
        x1, y1, x2, y2 = rects[0]
        return max(0, x2 - x1) * max(0, y2 - y1)

    events: List[Tuple[int, int, int, int]] = []
    for x1, y1, x2, y2 in rects:
        if x2 > x1 and y2 > y1:
            events.append((x1, 1, y1, y2))
            events.append((x2, -1, y1, y2))
    if not events:
        return 0
    events.sort(key=lambda e: e[0])

    active: List[Tuple[int, int]] = []
    total_area = 0
    prev_x = events[0][0]
    i = 0
    n = len(events)

    while i < n:
        cur_x = events[i][0]
        dx = cur_x - prev_x
        if dx > 0 and active:
            # Merge active Y intervals
            sorted_y = sorted(active)
            cur_y1, cur_y2 = sorted_y[0]
            covered_y = 0
            for ny1, ny2 in sorted_y[1:]:
                if ny1 <= cur_y2:
                    if ny2 > cur_y2:
                        cur_y2 = ny2
                else:
                    covered_y += cur_y2 - cur_y1
                    cur_y1, cur_y2 = ny1, ny2
            covered_y += cur_y2 - cur_y1
            total_area += dx * covered_y

        while i < n and events[i][0] == cur_x:
            _, delta, y1, y2 = events[i]
            if delta == 1:
                active.append((y1, y2))
            else:
                active.remove((y1, y2))
            i += 1
        prev_x = cur_x

    return total_area


def parse_sol_text(sol_text: str) -> Tuple[Dict[str, str], List[PlacedBox]]:
    """Strictly parse a 3D-CLP .sol file into (headers, placed_boxes)."""
    headers: Dict[str, str] = {}
    boxes: List[PlacedBox] = []
    known_headers = {
        "MODE",
        "METHOD",
        "INSTANCE",
        "CONTAINER",
        "CONTAINER_VOL",
        "PACKED_VOL",
        "UTILIZATION",
        "BOXES",
        "TIME",
    }

    lines = sol_text.splitlines()
    if not any(line.strip() for line in lines):
        raise VerificationError("EMPTY_SOL", "Solution text is empty")

    for line_no, raw in enumerate(lines, 1):
        line = raw.strip()
        if not line:
            continue
        parts = line.split()
        tag = parts[0]
        if tag == "BOX":
            if len(parts) != 8:
                raise VerificationError(
                    "MALFORMED_BOX",
                    f"Line {line_no}: expected 7 integers after BOX, got {len(parts) - 1}: {line!r}",
                )
            try:
                vals = [int(tok) for tok in parts[1:]]
            except ValueError as exc:
                raise VerificationError(
                    "NON_INT_BOX",
                    f"Line {line_no}: non-integer BOX coordinates/dimensions: {line!r}",
                ) from exc
            tid, x, y, z, dx, dy, dz = vals
            boxes.append(PlacedBox(line_no, tid, x, y, z, dx, dy, dz))
        elif tag in known_headers:
            if len(parts) < 2:
                raise VerificationError(
                    "MALFORMED_HEADER",
                    f"Line {line_no}: header {tag} missing value",
                )
            if tag in headers:
                raise VerificationError(
                    "DUPLICATE_HEADER",
                    f"Line {line_no}: duplicate header {tag}",
                )
            headers[tag] = " ".join(parts[1:])
        else:
            raise VerificationError(
                "UNKNOWN_DIRECTIVE",
                f"Line {line_no}: unknown line directive {tag!r}: {line!r}",
            )

    return headers, boxes


def verify_solution(
    instance: BRInstance,
    sol_text: str,
    *,
    require_nonempty: bool = True,
) -> VerificationResult:
    """Verify a .sol text against a BRInstance. Raises VerificationError on any violation."""
    headers, boxes = parse_sol_text(sol_text)
    L, W, H = instance.container
    c_vol = instance.container_volume

    # Header consistency checks (when header fields are present)
    if "MODE" in headers and headers["MODE"] != "3dclp_full_support":
        raise VerificationError(
            "INVALID_MODE",
            f"Expected MODE 3dclp_full_support, got {headers['MODE']!r}",
        )
    if "INSTANCE" in headers:
        try:
            hdr_inst = int(headers["INSTANCE"])
        except ValueError as exc:
            raise VerificationError("MALFORMED_HEADER", f"Bad INSTANCE header: {headers['INSTANCE']!r}") from exc
        if hdr_inst != instance.inst_id:
            raise VerificationError(
                "INSTANCE_MISMATCH",
                f"Header INSTANCE={hdr_inst} != expected {instance.inst_id}",
            )
    if "CONTAINER" in headers:
        cparts = headers["CONTAINER"].split()
        if len(cparts) != 3:
            raise VerificationError("MALFORMED_HEADER", f"Bad CONTAINER header: {headers['CONTAINER']!r}")
        try:
            hdr_dims = tuple(int(v) for v in cparts)
        except ValueError as exc:
            raise VerificationError("MALFORMED_HEADER", f"Non-integer CONTAINER header: {headers['CONTAINER']!r}") from exc
        if hdr_dims != instance.container:
            raise VerificationError(
                "CONTAINER_MISMATCH",
                f"Header CONTAINER={hdr_dims} != expected {instance.container}",
            )
    if "CONTAINER_VOL" in headers:
        try:
            hdr_cvol = int(headers["CONTAINER_VOL"])
        except ValueError as exc:
            raise VerificationError("MALFORMED_HEADER", f"Bad CONTAINER_VOL header: {headers['CONTAINER_VOL']!r}") from exc
        if hdr_cvol != c_vol:
            raise VerificationError(
                "CONTAINER_VOL_MISMATCH",
                f"Header CONTAINER_VOL={hdr_cvol} != exact {c_vol}",
            )
    if "BOXES" in headers:
        try:
            hdr_boxes = int(headers["BOXES"])
        except ValueError as exc:
            raise VerificationError("MALFORMED_HEADER", f"Bad BOXES header: {headers['BOXES']!r}") from exc
        if hdr_boxes != len(boxes):
            raise VerificationError(
                "BOX_COUNT_HEADER_MISMATCH",
                f"Header BOXES={hdr_boxes} != actual BOX lines {len(boxes)}",
            )

    if require_nonempty and not boxes:
        raise VerificationError("EMPTY_PACKING", "Solution places 0 boxes")

    # 1. Container bounds + 2. Box types & counts + 3. C1 Orientation
    type_counts: Counter = Counter()
    packed_vol = 0
    for b in boxes:
        if b.dx <= 0 or b.dy <= 0 or b.dz <= 0:
            raise VerificationError(
                "NON_POSITIVE_DIM",
                f"Line {b.line_no}: non-positive box dimension ({b.dx}, {b.dy}, {b.dz})",
            )
        if b.x < 0 or b.y < 0 or b.z < 0 or b.x2 > L or b.y2 > W or b.z2 > H:
            raise VerificationError(
                "OUT_OF_BOUNDS",
                f"Line {b.line_no}: box [{b.x},{b.x2}]x[{b.y},{b.y2}]x[{b.z},{b.z2}] "
                f"exceeds container [0,{L}]x[0,{W}]x[0,{H}]",
            )
        spec = instance.box_types.get(b.type_id)
        if spec is None:
            raise VerificationError(
                "UNKNOWN_BOX_TYPE",
                f"Line {b.line_no}: unknown box type_id={b.type_id}",
            )
        if (b.dx, b.dy, b.dz) not in spec.allowed_orientations:
            raise VerificationError(
                "FORBIDDEN_ROTATION",
                f"Line {b.line_no}: type {b.type_id} placed as ({b.dx},{b.dy},{b.dz}) "
                f"not allowed by dims={spec.dims} flags={spec.vert_flags} "
                f"(allowed={sorted(spec.allowed_orientations)})",
            )
        type_counts[b.type_id] += 1
        if type_counts[b.type_id] > spec.qty:
            raise VerificationError(
                "EXCESS_BOX_COUNT",
                f"Line {b.line_no}: type {b.type_id} count {type_counts[b.type_id]} exceeds available qty {spec.qty}",
            )
        packed_vol += b.volume

    # 4. Zero 3D overlap (exact sweep-prune along X)
    by_x = sorted(boxes, key=lambda b: b.x)
    n_boxes = len(by_x)
    for i in range(n_boxes):
        a = by_x[i]
        ax2 = a.x2
        for j in range(i + 1, n_boxes):
            b = by_x[j]
            if b.x >= ax2:
                break
            if a.y < b.y2 and b.y < a.y2 and a.z < b.z2 and b.z < a.z2:
                raise VerificationError(
                    "OVERLAP_3D",
                    f"Boxes at lines {a.line_no} and {b.line_no} overlap in 3D: "
                    f"[{a.x},{a.x2}]x[{a.y},{a.y2}]x[{a.z},{a.z2}] vs "
                    f"[{b.x},{b.x2}]x[{b.y},{b.y2}]x[{b.z},{b.z2}]",
                )

    # 5. Exact 100% bottom-face support (C1 full support)
    by_top_z: Dict[int, List[PlacedBox]] = defaultdict(list)
    for b in boxes:
        by_top_z[b.z2].append(b)

    for b in boxes:
        if b.z == 0:
            continue
        supporters = by_top_z.get(b.z)
        if not supporters:
            raise VerificationError(
                "FLOATING_BOX",
                f"Line {b.line_no}: box at z={b.z} has zero boxes with top face at z={b.z}",
            )
        clipped: List[Tuple[int, int, int, int]] = []
        bx1, by1, bx2, by2 = b.x, b.y, b.x2, b.y2
        for s in supporters:
            ix1 = bx1 if bx1 > s.x else s.x
            ix2 = bx2 if bx2 < s.x2 else s.x2
            if ix2 <= ix1:
                continue
            iy1 = by1 if by1 > s.y else s.y
            iy2 = by2 if by2 < s.y2 else s.y2
            if iy2 <= iy1:
                continue
            clipped.append((ix1, iy1, ix2, iy2))

        needed_area = b.dx * b.dy
        if not clipped:
            raise VerificationError(
                "FLOATING_BOX",
                f"Line {b.line_no}: box [{bx1},{bx2}]x[{by1},{by2}] at z={b.z} has 0/{needed_area} XY support",
            )
        covered_area = exact_rect_union_area(clipped)
        if covered_area != needed_area:
            pct = 100.0 * covered_area / needed_area
            raise VerificationError(
                "PARTIAL_SUPPORT",
                f"Line {b.line_no}: box [{bx1},{bx2}]x[{by1},{by2}] at z={b.z} has only "
                f"{covered_area}/{needed_area} ({pct:.4f}%) bottom-face support (requires 100%)",
            )

    # 6. Exact volume & utilization cross-check
    exact_util_pct = 100.0 * packed_vol / c_vol
    if "PACKED_VOL" in headers:
        try:
            hdr_pvol = int(headers["PACKED_VOL"])
        except ValueError as exc:
            raise VerificationError("MALFORMED_HEADER", f"Bad PACKED_VOL header: {headers['PACKED_VOL']!r}") from exc
        if hdr_pvol != packed_vol:
            raise VerificationError(
                "PACKED_VOL_MISMATCH",
                f"Header PACKED_VOL={hdr_pvol} != recomputed exact {packed_vol}",
            )
    if "UTILIZATION" in headers:
        try:
            hdr_util = float(headers["UTILIZATION"])
        except ValueError as exc:
            raise VerificationError("MALFORMED_HEADER", f"Bad UTILIZATION header: {headers['UTILIZATION']!r}") from exc
        if abs(hdr_util - exact_util_pct) > 1e-3:
            raise VerificationError(
                "UTILIZATION_MISMATCH",
                f"Header UTILIZATION={hdr_util} deviates from exact {exact_util_pct:.6f}%",
            )

    return VerificationResult(
        ok=True,
        inst_id=instance.inst_id,
        box_count=len(boxes),
        packed_volume=packed_vol,
        container_volume=c_vol,
        utilization_pct=round(exact_util_pct, 6),
    )


def verify_solution_safe(
    instance: BRInstance, sol_text: str, *, require_nonempty: bool = True
) -> VerificationResult:
    """Non-throwing wrapper returning VerificationResult with ok=False on error."""
    try:
        return verify_solution(instance, sol_text, require_nonempty=require_nonempty)
    except VerificationError as exc:
        return VerificationResult(
            ok=False,
            inst_id=instance.inst_id,
            box_count=0,
            packed_volume=0,
            container_volume=instance.container_volume,
            utilization_pct=0.0,
            error_code=exc.code,
            error_message=exc.message,
        )


def _infer_class_and_inst(name: str) -> Optional[Tuple[int, int]]:
    """Infer (class_idx, inst_id) from paths like BR10_21.sol or BR10_21/clp_neon_ab.sol."""
    m = re.search(r"BR(\d+)_(\d+)(?:\.sol|/)", name)
    if m:
        return int(m.group(1)), int(m.group(2))
    return None


def verify_batch_entries(
    br_dir: Path,
    entries: Iterable[Tuple[str, str]],
) -> Dict[str, object]:
    """Verify an iterable of (label, sol_text) entries against BR*.txt files in br_dir."""
    br_cache: Dict[int, Dict[int, BRInstance]] = {}
    records: List[Dict[str, object]] = []
    passed = 0
    failed = 0

    for label, sol_text in entries:
        inferred = _infer_class_and_inst(label)
        if inferred is None:
            failed += 1
            records.append(
                {
                    "label": label,
                    "ok": False,
                    "error_code": "UNPARSEABLE_NAME",
                    "error_message": f"Cannot infer BR<c>_<i> from {label!r}",
                }
            )
            continue
        cls_idx, inst_id = inferred
        if cls_idx not in br_cache:
            br_path = br_dir / f"BR{cls_idx}.txt"
            if not br_path.is_file():
                raise FileNotFoundError(f"Missing BR file: {br_path}")
            br_cache[cls_idx] = load_br_file(br_path)
        inst = br_cache[cls_idx][inst_id]
        res = verify_solution_safe(inst, sol_text)
        if res.ok:
            passed += 1
        else:
            failed += 1
        records.append(
            {
                "label": label,
                "class": cls_idx,
                "inst_id": inst_id,
                "ok": res.ok,
                "box_count": res.box_count,
                "packed_volume": res.packed_volume,
                "container_volume": res.container_volume,
                "utilization_pct": res.utilization_pct,
                "error_code": res.error_code,
                "error_message": res.error_message,
            }
        )

    return {
        "total": passed + failed,
        "passed": passed,
        "failed": failed,
        "all_ok": failed == 0 and passed > 0,
        "records": records,
    }


def verify_tarball(br_dir: Path, tarball_path: Path) -> Dict[str, object]:
    """Replay cleanroom verification on every .sol member inside a .tar.gz archive."""
    entries: List[Tuple[str, str]] = []
    with tarfile.open(tarball_path, "r:gz") as tf:
        for member in sorted(tf.getmembers(), key=lambda m: m.name):
            if not member.isfile() or not member.name.endswith(".sol"):
                continue
            fh = tf.extractfile(member)
            if fh is None:
                continue
            sol_text = fh.read().decode("utf-8")
            entries.append((member.name, sol_text))
    report = verify_batch_entries(br_dir, entries)
    report["tarball"] = str(tarball_path)
    return report


def _canonical_sol_member(cls_idx: int, inst_id: int, solver: str) -> str:
    return f"BR{cls_idx}_{inst_id}/{solver}.sol"


def _parse_sol_member_key(member_name: str) -> Optional[Tuple[int, int, str]]:
    """Parse canonical tarball member `BR<c>_<i>/<solver>.sol` -> (cls_idx, inst_id, solver)."""
    norm = member_name.lstrip("./")
    m = re.fullmatch(r"BR(\d+)_(\d+)/([A-Za-z0-9_.-]+)\.sol", norm)
    if not m:
        return None
    return int(m.group(1)), int(m.group(2)), m.group(3)


def verify_bijection(
    br_dir: Path,
    results_json_path: Path,
    tarball_paths: Sequence[Path],
) -> Dict[str, object]:
    """Enforce strict 1-to-1 bijection between scored rows in results JSON and .sol tarball(s).

    Checks:
      1. Exact 1-to-1 bijection of `(budget, class, instance, solver)` keys between results JSON
         and `.sol` members across `tarball_paths` (0 missing, 0 extra, 0 duplicates).
      2. Exact byte-level `sol_sha256` match between every tarball `.sol` and its scored row.
      3. Full clean-room replay of every `.sol` against canonical `BR<c>.txt` instance AND exact
         integer `volume` and `boxes`/`box_count` match against the scored row (catches swapped
         valid solutions even if headers or hashes were tampered).
    """
    data = json.loads(results_json_path.read_text(encoding="utf-8"))
    rows = data.get("instances")
    if rows is None:
        rows = data.get("rows")
    if not isinstance(rows, list):
        raise ValueError(f"Results JSON {results_json_path} missing list field 'instances' or 'rows'")

    mode = data.get("mode", "paired")
    expected_solvers = ("clp_neon_ab", "metasolver") if mode == "paired" else ("clp_neon_ab",)
    default_budget = (data.get("budgets") or {}).get("time_limit_sec")
    if default_budget is None and data.get("time_limits_sec"):
        default_budget = data["time_limits_sec"][0]

    errors: List[Dict[str, object]] = []
    expected_map: Dict[Tuple[int, int, str], Dict[str, object]] = {}
    expected_budget_keys: Set[Tuple[object, int, int, str]] = set()

    for idx, row in enumerate(rows):
        cls_idx = int(row["class"])
        inst_id = int(row["inst_index_1based"])
        budget = row.get("budget_sec", default_budget)
        results_obj = row.get("results") or {}
        for solver in expected_solvers:
            if solver not in results_obj:
                errors.append(
                    {
                        "code": "MISSING_SOLVER_ROW",
                        "message": f"Row {idx} BR{cls_idx}#{inst_id} missing solver {solver!r}",
                    }
                )
                continue
            sr = results_obj[solver]
            key = (cls_idx, inst_id, solver)
            bkey = (budget, cls_idx, inst_id, solver)
            if key in expected_map:
                errors.append(
                    {
                        "code": "DUPLICATE_RESULT_KEY",
                        "message": f"Duplicate scored key {key} in {results_json_path}",
                    }
                )
                continue
            expected_budget_keys.add(bkey)

            expected_fname = _canonical_sol_member(cls_idx, inst_id, solver)
            recorded_fname = sr.get("sol_filename")
            if recorded_fname is not None and recorded_fname.lstrip("./") != expected_fname:
                errors.append(
                    {
                        "code": "SOL_FILENAME_MISMATCH",
                        "key": list(key),
                        "message": f"Recorded sol_filename={recorded_fname!r} != canonical {expected_fname!r}",
                    }
                )

            expected_map[key] = {
                "budget_sec": budget,
                "class": cls_idx,
                "inst_id": inst_id,
                "solver": solver,
                "sol_filename": expected_fname,
                "status": sr.get("status"),
                "sol_sha256": sr.get("sol_sha256"),
                "volume": sr.get("volume"),
                "boxes": sr.get("boxes") if sr.get("boxes") is not None else sr.get("box_count"),
            }

    # Read all .sol members from all tarballs, checking for duplicates and malformed paths
    tar_members: Dict[Tuple[int, int, str], Tuple[str, bytes, str]] = {}
    for tp in tarball_paths:
        if not tp.is_file():
            errors.append({"code": "MISSING_TARBALL", "message": f"Tarball not found: {tp}"})
            continue
        with tarfile.open(tp, "r:gz") as tf:
            for member in tf.getmembers():
                if not member.isfile() or not member.name.endswith(".sol"):
                    continue
                parsed = _parse_sol_member_key(member.name)
                if parsed is None:
                    errors.append(
                        {
                            "code": "UNPARSEABLE_TARBALL_SOL",
                            "message": f"Tarball {tp.name} has non-canonical .sol member: {member.name!r}",
                        }
                    )
                    continue
                if parsed in tar_members:
                    errors.append(
                        {
                            "code": "DUPLICATE_TARBALL_MEMBER",
                            "key": list(parsed),
                            "message": f"Duplicate .sol member {member.name!r} across tarballs (also in {tar_members[parsed][2]})",
                        }
                    )
                    continue
                fh = tf.extractfile(member)
                raw = fh.read() if fh is not None else b""
                tar_members[parsed] = (member.name, raw, tp.name)

    expected_keys = set(expected_map.keys())
    tar_keys = set(tar_members.keys())

    missing_in_tar = sorted(expected_keys - tar_keys)
    extra_in_tar = sorted(tar_keys - expected_keys)
    for k in missing_in_tar:
        errors.append(
            {
                "code": "MISSING_TARBALL_SOL",
                "key": list(k),
                "message": f"Expected .sol {_canonical_sol_member(*k)} missing from tarball(s)",
            }
        )
    for k in extra_in_tar:
        errors.append(
            {
                "code": "EXTRA_TARBALL_SOL",
                "key": list(k),
                "message": f"Unexpected extra .sol {_canonical_sol_member(*k)} found in tarball(s)",
            }
        )

    # Byte-level SHA-256 + cleanroom replay + exact integer volume & box-count check
    br_cache: Dict[int, Dict[int, BRInstance]] = {}
    verified_count = 0

    for key in sorted(expected_keys & tar_keys):
        cls_idx, inst_id, solver = key
        rec = expected_map[key]
        member_name, raw_bytes, tar_name = tar_members[key]

        actual_sha = hashlib.sha256(raw_bytes).hexdigest()
        recorded_sha = rec["sol_sha256"]
        if not recorded_sha or actual_sha != recorded_sha:
            errors.append(
                {
                    "code": "BIJECTION_SHA256_MISMATCH",
                    "key": list(key),
                    "message": (
                        f"{member_name} ({tar_name}): actual sha256={actual_sha} != "
                        f"recorded sha256={recorded_sha}"
                    ),
                }
            )
            continue

        if cls_idx not in br_cache:
            br_path = br_dir / f"BR{cls_idx}.txt"
            if not br_path.is_file():
                raise FileNotFoundError(f"Missing BR file: {br_path}")
            br_cache[cls_idx] = load_br_file(br_path)

        inst = br_cache[cls_idx][inst_id]
        sol_text = raw_bytes.decode("utf-8", errors="replace")
        vres = verify_solution_safe(inst, sol_text)
        if not vres.ok:
            errors.append(
                {
                    "code": f"CLEANROOM_{vres.error_code}",
                    "key": list(key),
                    "message": f"{member_name}: {vres.error_code}: {vres.error_message}",
                }
            )
            continue

        if rec["volume"] is None or int(rec["volume"]) != vres.packed_volume:
            errors.append(
                {
                    "code": "BIJECTION_VOLUME_MISMATCH",
                    "key": list(key),
                    "message": (
                        f"{member_name}: replayed volume={vres.packed_volume} != "
                        f"recorded volume={rec['volume']}"
                    ),
                }
            )
            continue

        if rec["boxes"] is None or int(rec["boxes"]) != vres.box_count:
            errors.append(
                {
                    "code": "BIJECTION_BOXES_MISMATCH",
                    "key": list(key),
                    "message": (
                        f"{member_name}: replayed boxes={vres.box_count} != "
                        f"recorded boxes={rec['boxes']}"
                    ),
                }
            )
            continue

        verified_count += 1

    all_ok = len(errors) == 0 and verified_count == len(expected_keys) and len(expected_keys) > 0
    return {
        "all_ok": all_ok,
        "results_json": str(results_json_path),
        "tarballs": [str(p) for p in tarball_paths],
        "expected_sol_keys": len(expected_keys),
        "expected_budget_keys": len(expected_budget_keys),
        "tarball_sol_members": len(tar_keys),
        "verified_bijection_count": verified_count,
        "missing_in_tarball": len(missing_in_tar),
        "extra_in_tarball": len(extra_in_tar),
        "error_count": len(errors),
        "errors": errors[:50],
    }


def run_self_test() -> int:
    """Run synthetic positive tests + 7 strict negative tamper controls.

    ALL positive controls MUST PASS and ALL negative tamper controls MUST FAIL with
    their exact expected error code.
    """
    # Synthetic instance: container 100 x 100 x 100 (vol = 1,000,000)
    # Type 1: dims (20, 10, 10), flags (0, 0, 1) -> ONLY dz=10 allowed (20x10x10 or 10x20x10), qty=4
    # Type 2: dims (10, 10, 10), flags (1, 1, 1) -> 10x10x10, qty=5
    # Type 3: dims (10, 10, 5), flags (0, 0, 1) -> ONLY dz=5 allowed, qty=2
    br_text = "\n".join(
        [
            "1",
            "1 999999",
            "100 100 100",
            "3",
            "1 20 0 10 0 10 1 4",
            "2 10 1 10 1 10 1 5",
            "3 10 0 10 0 5 1 2",
        ]
    )
    inst = parse_br_text(br_text, "selftest")[1]

    # Positive Control 1: Floor + bridged 100% support across two lower boxes + rotated XY
    valid_bridged = "\n".join(
        [
            "MODE 3dclp_full_support",
            "INSTANCE 1",
            "CONTAINER 100 100 100",
            "CONTAINER_VOL 1000000",
            "PACKED_VOL 4000",
            "UTILIZATION 0.400000",
            "BOXES 3",
            "BOX 2 0 0 0 10 10 10",     # vol 1000, covers [0,10]x[0,10] at z=10
            "BOX 2 10 0 0 10 10 10",    # vol 1000, covers [10,20]x[0,10] at z=10
            "BOX 1 0 0 10 20 10 10",    # vol 2000, bridged 100% across both Type-2 boxes
        ]
    )
    res_valid = verify_solution(inst, valid_bridged)
    assert res_valid.ok and res_valid.packed_volume == 4000 and res_valid.utilization_pct == 0.4

    # Positive Control 2: Valid XY swap for Type 1 (10x20x10 has dz=10 with r3=1)
    valid_xy_rot = "\n".join(
        [
            "MODE 3dclp_full_support",
            "INSTANCE 1",
            "CONTAINER 100 100 100",
            "BOXES 1",
            "BOX 1 0 0 0 10 20 10",
        ]
    )
    res_rot = verify_solution(inst, valid_xy_rot)
    assert res_rot.ok and res_rot.packed_volume == 2000

    # Negative Tamper Controls (ALL MUST FAIL with exact expected error code!)
    tamper_cases: List[Tuple[str, str, str]] = [
        (
            "overlap_3d",
            "OVERLAP_3D",
            "\n".join(
                [
                    "MODE 3dclp_full_support",
                    "BOX 2 0 0 0 10 10 10",
                    "BOX 2 9 0 0 10 10 10",  # overlaps by 1 unit in X
                ]
            ),
        ),
        (
            "floating_box",
            "FLOATING_BOX",
            "\n".join(
                [
                    "MODE 3dclp_full_support",
                    "BOX 2 0 0 0 10 10 10",
                    "BOX 2 50 50 10 10 10 10",  # z=10 with nothing below
                ]
            ),
        ),
        (
            "partial_support_99pct",
            "PARTIAL_SUPPORT",
            "\n".join(
                [
                    # Bottom face is 10x10 = 100 sq units at z=10.
                    # Place 3 boxes underneath covering 99/100 sq units? Better: use a custom
                    # 100x100 box instance or shift a 10x10 box by 1 unit -> 90%, AND also test
                    # exact 99% (99/100) in a dedicated instance below!
                    "MODE 3dclp_full_support",
                    "BOX 2 0 0 0 10 10 10",
                    "BOX 2 1 0 10 10 10 10",  # shifted 1 unit -> 90/100 support
                ]
            ),
        ),
        (
            "out_of_bounds",
            "OUT_OF_BOUNDS",
            "\n".join(
                [
                    "MODE 3dclp_full_support",
                    "BOX 2 95 0 0 10 10 10",  # x2=105 > 100
                ]
            ),
        ),
        (
            "extra_box_count",
            "EXCESS_BOX_COUNT",
            "\n".join(
                [
                    "MODE 3dclp_full_support",
                    "BOX 3 0 0 0 10 10 5",
                    "BOX 3 10 0 0 10 10 5",
                    "BOX 3 20 0 0 10 10 5",  # Type 3 qty is 2 -> 3rd box MUST FAIL
                ]
            ),
        ),
        (
            "forbidden_rotation",
            "FORBIDDEN_ROTATION",
            "\n".join(
                [
                    "MODE 3dclp_full_support",
                    "BOX 1 0 0 0 10 10 20",  # Type 1 has d1=20 with r1=0 -> vertical 20 FORBIDDEN
                ]
            ),
        ),
        (
            "header_volume_tamper",
            "PACKED_VOL_MISMATCH",
            "\n".join(
                [
                    "MODE 3dclp_full_support",
                    "PACKED_VOL 999999",
                    "BOX 2 0 0 0 10 10 10",
                ]
            ),
        ),
    ]

    # Exact 99.00% support tamper test (99 out of 100 sq units supported -> 1x1 missing corner!)
    br_99 = "\n".join(
        [
            "1",
            "1 12345",
            "100 100 100",
            "3",
            "1 10 0 10 0 10 1 1",   # top box 10x10x10 (area 100)
            "2 9 0 10 0 10 1 1",    # support strip 9x10 (area 90)
            "3 1 0 9 0 10 1 1",     # support strip 1x9 (area 9) -> total 99/100 = 99.0%
        ]
    )
    inst_99 = parse_br_text(br_99, "selftest_99pct")[1]
    sol_99 = "\n".join(
        [
            "MODE 3dclp_full_support",
            "BOX 2 0 0 0 9 10 10",
            "BOX 3 9 0 0 1 9 10",
            "BOX 1 0 0 10 10 10 10",  # missing [9,10]x[9,10] (1 sq unit out of 100 -> 99.0%)
        ]
    )

    print("SELF-TEST POSITIVE CONTROLS:")
    print(f"  [PASS] valid_bridged: vol={res_valid.packed_volume} util={res_valid.utilization_pct:.6f}%")
    print(f"  [PASS] valid_xy_rot:  vol={res_rot.packed_volume} util={res_rot.utilization_pct:.6f}%")
    print("SELF-TEST NEGATIVE TAMPER CONTROLS (all MUST be rejected):")

    for name, expected_code, sol in tamper_cases:
        res = verify_solution_safe(inst, sol)
        if res.ok or res.error_code != expected_code:
            print(
                f"  [FAIL] tamper={name}: expected rejection {expected_code}, "
                f"got ok={res.ok} code={res.error_code} msg={res.error_message}",
                file=sys.stderr,
            )
            return 1
        print(f"  [REJECTED AS EXPECTED] {name:<24s} -> {res.error_code}: {res.error_message}")

    res_99 = verify_solution_safe(inst_99, sol_99)
    if res_99.ok or res_99.error_code != "PARTIAL_SUPPORT":
        print(
            f"  [FAIL] tamper=exact_99_00pct_support: expected PARTIAL_SUPPORT, "
            f"got ok={res_99.ok} code={res_99.error_code}",
            file=sys.stderr,
        )
        return 1
    print(f"  [REJECTED AS EXPECTED] {'exact_99_00pct_support':<24s} -> {res_99.error_code}: {res_99.error_message}")

    # Bijection positive control + SWAPPED_VALID_SOL negative tamper control (Astra #57)
    with tempfile.TemporaryDirectory(prefix="clp_bijection_selftest_") as td:
        tdir = Path(td)
        br_dir_st = tdir / "BR"
        br_dir_st.mkdir()
        # Two valid instances in BR1.txt with distinct valid solutions (different box counts & volumes)
        br_two = "\n".join(
            [
                "2",
                "1 1001",
                "100 100 100",
                "1",
                "1 10 1 10 1 10 1 5",
                "2 1002",
                "100 100 100",
                "1",
                "1 10 1 10 1 10 1 5",
            ]
        )
        (br_dir_st / "BR1.txt").write_text(br_two + "\n", encoding="utf-8")

        sol_1 = "\n".join(
            [
                "MODE 3dclp_full_support",
                "INSTANCE 1",
                "CONTAINER 100 100 100",
                "CONTAINER_VOL 1000000",
                "PACKED_VOL 1000",
                "UTILIZATION 0.100000",
                "BOXES 1",
                "BOX 1 0 0 0 10 10 10",
            ]
        ) + "\n"
        sol_2 = "\n".join(
            [
                "MODE 3dclp_full_support",
                "INSTANCE 2",
                "CONTAINER 100 100 100",
                "CONTAINER_VOL 1000000",
                "PACKED_VOL 2000",
                "UTILIZATION 0.200000",
                "BOXES 2",
                "BOX 1 0 0 0 10 10 10",
                "BOX 1 10 0 0 10 10 10",
            ]
        ) + "\n"
        sha_1 = hashlib.sha256(sol_1.encode("utf-8")).hexdigest()
        sha_2 = hashlib.sha256(sol_2.encode("utf-8")).hexdigest()

        res_payload = {
            "mode": "ab_only",
            "budgets": {"time_limit_sec": 30.0},
            "instances": [
                {
                    "class": 1,
                    "inst_index_1based": 1,
                    "budget_sec": 30.0,
                    "results": {
                        "clp_neon_ab": {
                            "status": "ok",
                            "sol_filename": "BR1_1/clp_neon_ab.sol",
                            "sol_sha256": sha_1,
                            "volume": 1000,
                            "boxes": 1,
                            "box_count": 1,
                        }
                    },
                },
                {
                    "class": 1,
                    "inst_index_1based": 2,
                    "budget_sec": 30.0,
                    "results": {
                        "clp_neon_ab": {
                            "status": "ok",
                            "sol_filename": "BR1_2/clp_neon_ab.sol",
                            "sol_sha256": sha_2,
                            "volume": 2000,
                            "boxes": 2,
                            "box_count": 2,
                        }
                    },
                },
            ],
        }
        res_json_st = tdir / "results_BR1.json"
        res_json_st.write_text(json.dumps(res_payload, indent=2) + "\n", encoding="utf-8")

        def write_tar(path: Path, mapping: Dict[str, str]) -> None:
            with tarfile.open(path, "w:gz") as tf:
                for arc, text in mapping.items():
                    raw = text.encode("utf-8")
                    ti = tarfile.TarInfo(name=arc)
                    ti.size = len(raw)
                    tf.addfile(ti, io.BytesIO(raw))

        # Positive bijection control
        good_tar = tdir / "good.tar.gz"
        write_tar(good_tar, {"BR1_1/clp_neon_ab.sol": sol_1, "BR1_2/clp_neon_ab.sol": sol_2})
        good_rep = verify_bijection(br_dir_st, res_json_st, [good_tar])
        if not good_rep["all_ok"] or good_rep["verified_bijection_count"] != 2:
            print(f"  [FAIL] bijection positive control failed: {good_rep}", file=sys.stderr)
            return 1
        print("  [PASS] valid_bijection_1to1: 2/2 exact SHA-256 + volume + boxes match")

        # Negative Control A: SWAPPED_VALID_SOL (raw swap in tarball -> SHA-256 mismatch)
        swapped_tar = tdir / "swapped.tar.gz"
        write_tar(swapped_tar, {"BR1_1/clp_neon_ab.sol": sol_2, "BR1_2/clp_neon_ab.sol": sol_1})
        swap_rep = verify_bijection(br_dir_st, res_json_st, [swapped_tar])
        if swap_rep["all_ok"] or swap_rep["error_count"] < 2:
            print(f"  [FAIL] tamper=SWAPPED_VALID_SOL unexpectedly passed: {swap_rep}", file=sys.stderr)
            return 1
        first_err = swap_rep["errors"][0]["code"]
        print(f"  [REJECTED AS EXPECTED] {'SWAPPED_VALID_SOL':<24s} -> {first_err} (errors={swap_rep['error_count']})")

        # Negative Control B: SWAPPED_VALID_SOL with forged hashes & matching INSTANCE header
        # (proves exact replayed volume & boxes check catches swapped valid solutions even if SHA-256s were rewritten!)
        sol_1_forged_hdr = sol_2.replace("INSTANCE 2", "INSTANCE 1")
        sol_2_forged_hdr = sol_1.replace("INSTANCE 1", "INSTANCE 2")
        forged_tar = tdir / "swapped_forged_sha.tar.gz"
        write_tar(forged_tar, {"BR1_1/clp_neon_ab.sol": sol_1_forged_hdr, "BR1_2/clp_neon_ab.sol": sol_2_forged_hdr})
        res_forged = json.loads(json.dumps(res_payload))
        res_forged["instances"][0]["results"]["clp_neon_ab"]["sol_sha256"] = hashlib.sha256(sol_1_forged_hdr.encode()).hexdigest()
        res_forged["instances"][1]["results"]["clp_neon_ab"]["sol_sha256"] = hashlib.sha256(sol_2_forged_hdr.encode()).hexdigest()
        res_forged_json = tdir / "results_BR1_forged.json"
        res_forged_json.write_text(json.dumps(res_forged, indent=2) + "\n", encoding="utf-8")
        forged_rep = verify_bijection(br_dir_st, res_forged_json, [forged_tar])
        if forged_rep["all_ok"] or not any(e["code"] == "BIJECTION_VOLUME_MISMATCH" for e in forged_rep["errors"]):
            print(f"  [FAIL] tamper=SWAPPED_VALID_SOL_FORGED_SHA unexpectedly passed: {forged_rep}", file=sys.stderr)
            return 1
        print(
            f"  [REJECTED AS EXPECTED] {'SWAPPED_VALID_SOL_REHASH':<24s} -> "
            f"{forged_rep['errors'][0]['code']} (errors={forged_rep['error_count']})"
        )

    total_neg = len(tamper_cases) + 3
    print(f"SELF-TEST SUMMARY: 3/3 positive PASS, {total_neg}/{total_neg} negative tamper controls REJECTED.")
    return 0


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="Cleanroom 3D-CLP C1 100% full-support .sol verifier")
    parser.add_argument("--self-test", action="store_true", help="Run built-in positive and negative tamper controls")
    parser.add_argument("--br-file", type=Path, help="Single BR*.txt instance file")
    parser.add_argument("--inst", type=int, help="1-based instance index within --br-file")
    parser.add_argument("--sol", type=Path, help="Single .sol file to verify")
    parser.add_argument("--br-dir", type=Path, help="Directory containing BR0.txt..BR15.txt")
    parser.add_argument("--sol-dir", type=Path, help="Directory of .sol files (recursive) to verify")
    parser.add_argument("--tarball", type=Path, help=".tar.gz archive of .sol files to verify")
    parser.add_argument(
        "--verify-bijection",
        nargs="+",
        metavar="PATH",
        help="Strict 1-to-1 bijection check: <results.json> <sols.tar.gz> [more_sols.tar.gz ...]",
    )
    parser.add_argument("--json-out", type=Path, help="Optional JSON report output path")
    args = parser.parse_args(argv)

    if args.self_test:
        return run_self_test()

    if args.verify_bijection is not None:
        if args.br_dir is None:
            parser.error("--verify-bijection requires --br-dir")
        if len(args.verify_bijection) < 2:
            parser.error("--verify-bijection requires <results.json> and at least one <sols.tar.gz>")
        results_json = Path(args.verify_bijection[0])
        tarballs = [Path(p) for p in args.verify_bijection[1:]]
        report = verify_bijection(args.br_dir, results_json, tarballs)
        if args.json_out:
            args.json_out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print(
            f"BIJECTION VERIFY {results_json.name} vs {len(tarballs)} tarball(s): "
            f"{report['verified_bijection_count']}/{report['expected_sol_keys']} PASS "
            f"(missing={report['missing_in_tarball']}, extra={report['extra_in_tarball']}, errors={report['error_count']})"
        )
        if not report["all_ok"]:
            for err in report["errors"][:10]:
                print(f"  ERROR [{err['code']}]: {err['message']}", file=sys.stderr)
        return 0 if report["all_ok"] else 1

    if args.sol is not None:
        if args.br_file is None or args.inst is None:
            parser.error("--sol requires --br-file and --inst")
        instances = load_br_file(args.br_file)
        if args.inst not in instances:
            print(f"ERROR: instance {args.inst} not found in {args.br_file}", file=sys.stderr)
            return 2
        res = verify_solution_safe(instances[args.inst], args.sol.read_text(encoding="utf-8"))
        out = {
            "sol": str(args.sol),
            "inst_id": res.inst_id,
            "ok": res.ok,
            "box_count": res.box_count,
            "packed_volume": res.packed_volume,
            "container_volume": res.container_volume,
            "utilization_pct": res.utilization_pct,
            "error_code": res.error_code,
            "error_message": res.error_message,
        }
        if args.json_out:
            args.json_out.write_text(json.dumps(out, indent=2) + "\n", encoding="utf-8")
        print(json.dumps(out))
        return 0 if res.ok else 1

    if args.sol_dir is not None:
        if args.br_dir is None:
            parser.error("--sol-dir requires --br-dir")
        sol_files = sorted(args.sol_dir.rglob("*.sol"))
        entries = [(str(p.relative_to(args.sol_dir)), p.read_text(encoding="utf-8")) for p in sol_files]
        report = verify_batch_entries(args.br_dir, entries)
        if args.json_out:
            args.json_out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print(
            f"VERIFIED DIR {args.sol_dir}: {report['passed']}/{report['total']} PASS "
            f"(failed={report['failed']})"
        )
        return 0 if report["all_ok"] else 1

    if args.tarball is not None:
        if args.br_dir is None:
            parser.error("--tarball requires --br-dir")
        report = verify_tarball(args.br_dir, args.tarball)
        if args.json_out:
            args.json_out.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print(
            f"VERIFIED TARBALL {args.tarball}: {report['passed']}/{report['total']} PASS "
            f"(failed={report['failed']})"
        )
        return 0 if report["all_ok"] else 1

    parser.print_help()
    return 2


if __name__ == "__main__":
    raise SystemExit(main())
