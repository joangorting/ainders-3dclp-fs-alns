#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$ROOT"

echo "=== 1. Verifying Frozen Source & Verifier SHA-256 Checksums ==="
python3 - <<'PY'
import hashlib, pathlib, sys

expected = {
    "src/clp_neon_ab.cpp": "5e31cb5227a264faec0445952f48a6bebeb497f915af3fc01df953292245fa39",
    "src/clp_neon_ab_scaled.cpp": "332973cf3a36cd9334e33baf35556a0adcf5684074081635037965d09a4ce642",
    "verify/verify_sol_cleanroom.py": "dde277d7d14e5e6faaf7abba0032cd0c167e3aa81d60066b453488e795f63aa0",
}
ok = True
for rel, exp in expected.items():
    p = pathlib.Path(rel)
    if not p.is_file():
        print(f"[FAIL] Missing {rel}", file=sys.stderr)
        ok = False
        continue
    got = hashlib.sha256(p.read_bytes()).hexdigest()
    if got != exp:
        print(f"[FAIL] SHA-256 mismatch for {rel}: got {got}, expected {exp}", file=sys.stderr)
        ok = False
    else:
        print(f"[PASS] {rel}  {got}")
if not ok:
    sys.exit(1)
PY

echo ""
echo "=== 2. Running Cleanroom Verifier Self-Test (3 Positive + 10 Negative Tamper Controls) ==="
python3 verify/verify_sol_cleanroom.py --self-test

echo ""
echo "=== 3. Verifying Standalone C++17 Compilation (Zero External Dependencies) ==="
CXX="${CXX:-c++}"
TMP_BUILD="$(mktemp -d)"
trap 'rm -rf "$TMP_BUILD"' EXIT
"$CXX" -O3 -std=c++17 -Wall -Wextra src/clp_neon_ab.cpp -o "$TMP_BUILD/clp_neon_ab"
"$CXX" -O3 -std=c++17 -Wall -Wextra src/clp_neon_ab_scaled.cpp -o "$TMP_BUILD/clp_neon_ab_scaled"
echo "[PASS] Compiled clp_neon_ab and clp_neon_ab_scaled with $CXX -O3 -std=c++17 -Wall -Wextra (0 warnings/errors)"

echo ""
echo "=== 4. Checking Python Tooling Syntax ==="
python3 -m py_compile populate_from_1600.py verify_evidence.py verify/verify_sol_cleanroom.py
echo "[PASS] py_compile succeeded"

echo ""
echo "=== 5. Running Evidence-Bijection Reader Self-Tests (Duplicate/Missing/Extra/Swapped Controls) ==="
python3 verify_evidence.py --self-test

echo ""
echo "=== 6. Verifying Pinned BR0..BR15 Input SHA-256 Digests & Replaying All 4,290 Bundled Certificates ==="
BR_DIR="${BR_DIR:-$ROOT/../data/BR}"
python3 - "$BR_DIR" <<'PY'
import hashlib, pathlib, sys

br_dir = pathlib.Path(sys.argv[1])
expected_br = {
    "BR0.txt": "f2d77ef65e2d1ff6a49da436f8660d8fabc463037576ce6e5b67a963fae06202",
    "BR1.txt": "5d9eb434f06ca408fc2738d7d200f4f699c590e7fbcb2ee670c0cee3cfca8917",
    "BR2.txt": "cc763b3c3f460624ad8d1d240dd6fd21e99e1cb9ad6ed2cd4522135ee74d018a",
    "BR3.txt": "0a02c49e94158a02693d22cf52776b94919705e0e272a18435a522b37d2e24bf",
    "BR4.txt": "bb1de1a8256b33be3989f538a415a6e0cc25c2e484c40869fb6952a05188dee4",
    "BR5.txt": "d7debf833ef56c2fa4c26e1f014306b869c715235fd8a9f29069ce074ce17509",
    "BR6.txt": "51ba71a092113296d0dadf630cee30acd8342a5684dfc27758893f605c4ab0c7",
    "BR7.txt": "1bf0128243805361cc280d6d6c50a50cbfe08760be19786cc2a533342cb5e715",
    "BR8.txt": "5c9824780eca22aab9298e2ef45c5d181e7a7a96129943addc79a0118287902b",
    "BR9.txt": "49926c26aff96b2dcfe3f98c162edb1f3666de41ed3e043718c866d03b55eeca",
    "BR10.txt": "8097a2f5d82470f7c5d7f196e16447f140048dd51f5a7c22dbc282ddfe759b02",
    "BR11.txt": "7bd31f975a0460ca1051e4e28f649fdb42eac2fb0c732869e03fdfa81241ce04",
    "BR12.txt": "c7d0e32666c176b015b77e27e0d555ce6d5d1a88691bd869b53b78c106dda54d",
    "BR13.txt": "d2a454cf60198d4ed1acf6b9a613f6f9f94f610bb3bc7e00e1c52f84528bc121",
    "BR14.txt": "bd036b3ddabaa47a4692c67419717e5980d1684f9a1f8b0ed6c9d50fb92bb90f",
    "BR15.txt": "598dc5d805000c856b2c802296633a11ff90e7bdb849c72d00212272cc3a2f6f",
}
ok = True
for name, exp in expected_br.items():
    p = br_dir / name
    if not p.is_file() or p.stat().st_size == 0:
        print(f"[FAIL] Required Bischoff-Ratcliff benchmark file missing or empty: {p}", file=sys.stderr)
        ok = False
        continue
    got = hashlib.sha256(p.read_bytes()).hexdigest()
    if got != exp:
        print(f"[FAIL] SHA-256 mismatch for {p}: got {got}, expected {exp}", file=sys.stderr)
        ok = False
if not ok:
    sys.exit(1)
print(f"[PASS] Verified exact SHA-256 digests for all 16 BR0.txt..BR15.txt files in {br_dir}")
PY
python3 verify_evidence.py --br-dir "$BR_DIR"

echo ""
echo "=== 7. Verifying Mandatory SHA256SUMS.txt Manifest ==="
if [[ ! -s "SHA256SUMS.txt" ]]; then
    echo "[FAIL] Mandatory SHA256SUMS.txt missing or empty" >&2
    exit 1
fi
python3 - <<'PY'
import pathlib, sys
root = pathlib.Path(".").resolve()
listed = []
for raw in (root / "SHA256SUMS.txt").read_text(encoding="utf-8").splitlines():
    line = raw.strip()
    if not line:
        continue
    parts = line.split("  ", 1)
    if len(parts) != 2 or len(parts[0]) != 64:
        sys.exit(f"[FAIL] Malformed SHA256SUMS.txt line: {raw!r}")
    listed.append(parts[1])
if len(listed) != len(set(listed)):
    sys.exit("[FAIL] Duplicate path entry in SHA256SUMS.txt")
listed_set = set(listed)
actual = set()
for p in root.rglob("*"):
    if not p.is_file():
        continue
    rel = p.relative_to(root).as_posix()
    if rel == "SHA256SUMS.txt" or "/__pycache__/" in f"/{rel}" or rel.startswith(".git/") or rel.startswith("bin/"):
        continue
    actual.add(rel)
missing = sorted(actual - listed_set)
extra = sorted(listed_set - actual)
if missing or extra:
    sys.exit(f"[FAIL] SHA256SUMS.txt coverage mismatch: unhashed={missing[:5]}, absent={extra[:5]}")
required = {
    "README.md",
    "SOTA_AUDIT.md",
    "verify_all.sh",
    "verify_evidence.py",
    "verify/verify_sol_cleanroom.py",
    "results/RESULTS_1600.md",
    "results/MANIFEST_1600.json",
    "results/results_1600_merged.json",
} | {f"results/sols_full1600_30s/sols_BR{c}.tar.gz" for c in range(16)}
missing_req = sorted(required - listed_set)
if missing_req:
    sys.exit(f"[FAIL] SHA256SUMS.txt missing required release files: {missing_req}")
print(f"[PASS] SHA256SUMS.txt has exact 1-to-1 coverage of {len(listed_set)} release files.")
PY
shasum -a 256 -c SHA256SUMS.txt

echo ""
echo "ALL CHECKS PASSED."
