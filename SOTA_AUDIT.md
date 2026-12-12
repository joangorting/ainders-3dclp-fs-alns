# 3D-CLP 2017–2026 Primary-Source SOTA & Comparator Audit (`BR0–BR15`, 100% Full Support, C1)

- **Audit Date (UTC):** `2026-12-09`
- **Scope:** Exact published 2017–2026 volume-utilization benchmarks on Bischoff & Ratcliff (1995) `BR1–BR7` and Davies & Bischoff (1999) `BR0`, `BR8–BR15` (`587 × 233 × 220`, C1 orientation flags), strictly separating **100% Full-Support** solvers from **unrestricted-support (0% minimum required support)** solvers.
- **Compliance:** Legal Open Access primary sources, public code/data repositories, and metadata APIs (OpenAlex, Crossref, Unpaywall, Zenodo, institutional repositories) only. Zero paywall or anti-bot bypasses; every unread paywalled table is explicitly logged below.

---

## 1. Executive Conclusion

Across all OpenAlex-indexed 2017–2026 works citing Araya et al. (2017), direct primary-source code audits of recent 2026 releases (Guesser et al., EJOR 2026; Quan et al., GECCO 2026), and primary metadata/abstract verification of Hajlaoui et al. (Eng. Optim. 2022/2023):

1. **Araya, Guerrero & Nuñez (COR 2017) `BSG-VCS` (`--fsb`) is the strongest comparable baseline identified among the inspected results** for 100% full-support C1 on `BR0–BR15` *(Hajlaoui et al., Eng. Optim. 2022/2023 full-text numeric tables and publisher-linked Figshare dataset are unread/unverified due to publisher paywall; its verbatim OpenAlex abstract reports homogeneous-box tests, heterogeneous generalization, and a remaining optimality gap relative to OR heuristics)*.
   - Published `30s` (1 thread): `BR1–15 = 92.92%` (`92.9185%`), `BR0–15 = 92.74%` (`92.7359%`), `BR1–7 = 94.95%`, `BR8–15 = 91.14%`.
   - Published `150s` (1 thread): `BR1–15 = 93.37%` (`93.3686%`), `BR0–15 = 93.16%` (`93.1591%`), `BR1–7 = 95.21%`, `BR8–15 = 91.76%`.
   - Published `3600s` upper reference horizon (Liu et al., COR 2025, Xeon Gold 6448H): `BR1–15 = 93.92%`, `BR0–15 = 93.68%`, `BR1–7 = 95.52%`, `BR8–15 = 92.53%`.
2. **Guesser, de Queiroz & Miyazawa (EJOR 2026)** and **Quan, Sun, López-Ibáñez et al. (GECCO 2026)** omit any vertical-support constraint (**0% minimum required support**) — verified directly from their public source code (both anchor blocks to the container ceiling and omit vertical-support checks in their verifiers). They are **not** 100% full-support comparators.
3. **Hajlaoui, Jaoua & Layeb (Eng. Optim. 2022/2023)** explicitly addresses SCLP with full support using a deep RL multilayer neural network. The full paper PDF is paywalled (`PAYWALLED / UNREAD`), so its exact numeric tables are not claimed as read; however, the authors' verbatim OpenAlex-indexed abstract states that experiments focused on homogeneous instances with generalization tests and explicitly notes that **"this learning-based optimization approach still has an optimality gap compared to the well-designed heuristics of the operations research literature."**
4. **Same-VM Comparator Rule:** Published 2017 numbers on legacy Xeon hardware do not exactly reproduce on modern cloud/ARM CPUs (e.g., patched `Metasolver` sits ~0.17–0.24 pp below published 2017 means on Colab AMD EPYC 7B12, mirroring Guesser et al. 2026's `-0.22 pp` re-run gap on the unsupported variant). Primary performance claims in this release therefore compare against **paired same-VM `Metasolver` (`BSG-VCS --fsb`)** with published 2017/2025 tables reported alongside as literature context.

---

## 2. Verified 100% Full-Support `BR0–BR15` Primary-Source Comparison

> **Provenance:**
> - **Araya et al. (2017) `BSG-VCS-30s` / `150s`:** Paper prose (`10.1016/j.cor.2017.01.002`) is `PAYWALLED / UNREAD`, while the complete 1,600-instance raw result tables are verified cell-by-cell (`6,400/6,400` cells, `0` diffs) across two public primary datasets: authors' `rilianx/Metasolver` sheet (`bsg_br_reference.csv`) and `araya_2017_original_results.ods` in Zenodo `10.5281/zenodo.19247237`, corroborated to 2 decimals on `BR1–BR7` (`150s`) by Silva et al. (COR 2020, OA Table 5).
> - **Liu, Smith-Miles, Wauters & Costa (COR 2025, `10.1016/j.cor.2025.107111`):** Verified directly from CC-BY PDF via KU Leuven Lirias (Table 3, p. 9; Xeon Gold 6448H, 3600s).
> - **Silva, Leão, Toledo & Wauters (COR 2020, `10.1016/j.cor.2020.105058`):** Verified directly from Green OA PDF via KU Leuven Lirias (Table 5, Test Case 1: C1 + full support, p. 18; 900s, 24 cores, CPLEX 12.8).
> - **Zhang, Gu, Fang, Ji & Zhang (CIE 2022, `10.1016/j.cie.2022.108302`):** Verified directly from Green OA PDF via Loughborough Univ. Repo (Tables 3–4, pp. 30–31). **Non-C1 caveat:** §3.2 permits all 6 orthogonal orientations (relaxing C1) and evaluates `BR1–BR7` only (`~50.16s` avg, still `-0.64 pp` below `BSG-VCS-30s` on `BR1–BR7`).

| Class (`K` types) | `BSG-VCS 30s` (Araya '17, 1t) | `BSG-VCS 150s` (Araya '17, 1t) | `BSG-VCS 3600s` (Liu '25 Tbl 3) | `BBCP 3600s` (Liu '25 Tbl 3, 8w) | `CP 3600s` (Liu '25 Tbl 3, 8w) | `Matheur. 900s` (Silva '20, 24c) | `ACO-Hyb ~50s` (Zhang '22, 6-rot†) |
|---|---:|---:|---:|---:|---:|---:|---:|
| `BR0` (1) | 90.00 | 90.02 | 89.96 | 82.01 | 47.23 | — | — |
| `BR1` (3) | 94.58 | 94.74 | 94.81 | 90.72 | 47.37 | 92.64 | 95.33† |
| `BR2` (5) | 95.20 | 95.38 | 95.57 | 90.10 | 44.12 | 92.88 | 94.87† |
| `BR3` (8) | 95.38 | 95.65 | 95.91 | 86.23 | 42.90 | 93.05 | 94.76† |
| `BR4` (10) | 95.22 | 95.48 | 95.81 | 83.77 | 40.89 | 92.54 | 94.43† |
| `BR5` (12) | 95.08 | 95.33 | 95.76 | 80.32 | 39.87 | 92.13 | 93.94† |
| `BR6` (15) | 94.89 | 95.23 | 95.61 | 77.71 | 39.13 | 91.85 | 93.52† |
| `BR7` (20) | 94.34 | 94.66 | 95.16 | 73.95 | 38.31 | 90.89 | 93.36† |
| `BR8` (30) | 93.29 | 93.73 | 94.41 | 66.96 | 36.73 | — | — |
| `BR9` (40) | 92.67 | 93.21 | 93.87 | 62.40 | 36.10 | — | — |
| `BR10` (50) | 92.11 | 92.65 | 93.39 | 59.08 | 34.69 | — | — |
| `BR11` (60) | 91.44 | 91.96 | 92.83 | 58.77 | 35.76 | — | — |
| `BR12` (70) | 90.74 | 91.35 | 92.34 | 56.81 | 37.21 | — | — |
| `BR13` (80) | 90.26 | 90.92 | 91.75 | 54.93 | 36.16 | — | — |
| `BR14` (90) | 89.63 | 90.40 | 91.14 | 52.45 | 36.24 | — | — |
| `BR15` (100) | 88.95 | 89.83 | 90.47 | 50.10 | 36.52 | — | — |
| **`BR1–7` Mean** | **94.95** (`94.9546`) | **95.21** (`95.2113`) | **95.52** | 83.26 | 41.80 | 92.28 | 94.31† |
| **`BR8–15` Mean** | **91.14** (`91.1370`) | **91.76** (`91.7562`) | **92.53** | 57.69 | 36.18 | — | — |
| **`BR1–15` Mean** | **92.92** (`92.9185`) | **93.37** (`93.3686`) | **93.92** | 69.62 | 38.80 | — | — |
| **`BR0–15` Mean** | **92.74** (`92.7359`) | **93.16** (`93.1591`) | **93.68** | 70.39 | 39.33 | — | — |

---

## 3. Primary-Source Code Audit: Why Guesser (EJOR 2026) & Quan (GECCO 2026) Enforce 0% Minimum Required Support

> **Warning on Mixing Regimes:** Dropping the 100% full-support constraint adds **`+2.61 pp`** on `BR1–15` (`+1.24 pp` on `BR1–7`, **`+3.81 pp`** on `BR8–15`) for the exact same `BSG-VCS-30s` algorithm (`92.92% → 95.53%`). Unsupported means (`95.91%` / `96.05%` in Guesser et al. 2026) must never be compared against 100% full-support solvers.

### 3.1 Guesser, de Queiroz & Miyazawa (EJOR 2026)
- **Primary Source Audited:** MIT-licensed `lucasguesserts/sclp-heuristic` (commit `75eec37`), verified identical to `3d_sclp_source_code.zip` in Zenodo `10.5281/zenodo.19247237`.
- **Code Proof (0% Minimum Required Support / Ceiling Anchoring):**
  1. **Zero CLI support flags or branches:** `grep -rniE "support|stabil|fsb|gravity|overhang|floating|full.?support"` across `include/`, `src/`, `app/`, `CMakeLists.txt`, `README.md` returns `0` matches; all 10 remote branches/tags have `0` FSB/support references (`CliParameters.hpp:133-157`).
  2. **Zero vertical support check in verifier:** `AllConstraints::check()` (`AllConstraints.hpp:16-24`) checks only non-empty packing, quantity, container bounds, orientation, and non-overlap.
  3. **Explicit 8-corner ceiling-hanging anchor:** `Anchor::value_of()` (`Anchor.hpp:110-116`) selects ceiling corners (`BACK_RIGHT_TOP`, etc.) whenever a space is closer to the ceiling than the floor, and `Anchor::position_at_corner()` (`Anchor.hpp:181-190`) shifts `z` upward to hang blocks from the ceiling in mid-air.
  4. **Unsupported guillotine blocks & uncropped 6-cut top spaces:** `GuillotineBlockGenerator::is_valid_join()` (`GuillotineBlockGenerator.hpp:104-167`) permits Z-axis overhangs and `<100%` internal fill (`>= 0.98` for `>= 30` types) with no tracked top-support rectangle; `EmptySpaceCutter::cut_space_top()` (`EmptySpaceCutter.cpp:114-127`) emits elevated spaces spanning the full parent `(x, y)` footprint over empty air.
- **Conclusion:** Supporting 100% full support in `sclp-heuristic` is not a toggle or patch; it requires rewriting 5 core subsystems (blocks, cutter, coplanar support merging, anchor, verifier).

### 3.2 Quan, Sun, López-Ibáñez et al. (GECCO 2026)
- **Primary Source Audited:** Zenodo `10.5281/zenodo.19367112` (`code.zip` + `GECCO_2026_3D_Packing_Supplementary.pdf`).
- **Code Proof (0% Minimum Required Support / Ceiling Anchoring, `BR0–BR7` Only):**
  1. **Verifier (`checker.py:17-102`):** Validates bounds, inventory, volume sum, and pairwise 3D overlap only; zero vertical-support check.
  2. **Ceiling-hanging anchor (`solver_utils.py:271-303`, `prompts.py:99-102`):** Sets `az = 1` and `pos_z = sp_z_max - block.h` near the ceiling; LLM prompt explicitly references stacking *"on the floor vs the ceiling"*.
  3. **Unconstrained 6-cut R-tree spaces & Z-joins (`ext.cpp:219-231, 314-343`):** Generates floating top spaces and unconstrained Z-stacked bounding boxes without internal box support coordinates.
  4. **Scope (`problem.py:173`):** Single-pass greedy loop evaluated only on `BR0–BR7` (`BR8–BR15` excluded).

### 3.3 Segregated Unsupported Reference Summary (For Hygiene Only — Do Not Compare Against Full-Support Scores)

| Regime | `BSG-VCS 30s` (Araya '17 pub, 0% sup.) | `A 30s` (Guesser re-run, no-TB) | `H 30s` (Guesser '26, no-TB) | `30-H 30s` (Guesser '26, Turbo) | `BSG-VCS 3600s` (Liu '25 Tbl 1) |
|---|---:|---:|---:|---:|---:|
| `BR0` (1) | 90.55 | 90.44 | 90.64 | 90.64 | 90.47 |
| `BR1–7` | 96.19 | 96.01 | 96.44 | 96.56 | 96.80 |
| `BR8–15` | 94.95 | 94.71 | 95.44 | 95.60 | 95.99 |
| **`BR1–15`** | **95.53** | **95.31** | **95.91** (`+0.59` vs `A`) | **96.05** | **96.37** |

---

## 4. Primary-Source Audit: Hajlaoui, Jaoua & Layeb (Eng. Optim. 2022/2023)

This audit specifically resolves Astra #57's open item on the one full-support paper listed as unread in `sota_2026_primary_tables.md:105`:

- **Exact Bibliographic Metadata (Verified via Crossref & OpenAlex `W4280613146`):**
  - **Title:** *Deep reinforcement learning for solving the single container loading problem*
  - **Authors:** Yakin Hajlaoui (GERAD & Polytechnique Montréal; LR-OASIS, ENIT, Univ. of Tunis El Manar), Amel Jaoua (LR-OASIS, ENIT), Safa Bhar Layeb (LR-OASIS, ENIT)
  - **Venue:** *Engineering Optimization*, Vol. 55, No. 4, pp. 668–684
  - **Dates:** Published online `2022-05-11`; print issue `2023-04-03`
  - **DOI:** `10.1080/0305215X.2021.2024177` (Publisher: Taylor & Francis / Informa UK Limited)
  - **Citations (as of `2026-12-09`):** 27 (OpenAlex) / 22 (Crossref)
- **Open-Access & Legal Availability Check:**
  - **OpenAlex:** `is_oa: false`, `oa_status: "closed"`, `any_repository_has_fulltext: false`.
  - **Unpaywall:** `is_oa: false`, `oa_status: "closed"`, `oa_locations: []`.
  - **Institutional Repository (`https://publications.polymtl.ca/50995/`):** Metadata stub only (0 PDF links).
  - **Access Status:** **`PAYWALLED / UNREAD`** for full PDF and numeric benchmark tables (zero paywall bypass attempted; zero numeric means fabricated).
- **Verbatim Author Abstract (Retrieved Legally from OpenAlex `abstract_inverted_index`):**
  > *"In this article, a new deep Reinforcement Learning (RL) model is proposed to solve the Single Container Loading Problem (SCLP) as well as the SCLP with full support. For that purpose, a multilayer neural network architecture is used. Computational experiments, conducted on benchmark instances with homogeneous boxes, revealed that the proposed model yields fairly good results compared to those found with state-of-the-art heuristics. Experiments have also shown good generalization capability of the proposed deep RL model to deal with both homogeneous and heterogeneous classes of instances. Nevertheless, this learning-based optimization approach still has an optimality gap compared to the well-designed heuristics of the operations research literature. Finally, the benefit of training the model under different levels of variability has been analysed. Results revealed that, for better performance, and if a company does not face high demand volatility, it is recommended to train the model under a low level of variability."*
- **Audit Conclusion:**
  1. Hajlaoui et al. (2022/2023) studies a deep RL approach to SCLP and SCLP with full support, primarily evaluated on homogeneous benchmark instances with generalization tests to heterogeneous instances.
  2. The authors explicitly report in their own abstract that their deep RL approach **still exhibits an optimality gap relative to well-designed operations research heuristics**.
  3. Because the exact per-class numeric tables and runtimes remain behind the Taylor & Francis paywall (`PAYWALLED / UNREAD`; the publisher landing page also links an author Figshare dataset whose contents were unverified here), we retain it in our transparent access ledger below and adopt Astra's disciplined publication wording: **`BSG-VCS` is the strongest comparable baseline identified among the inspected results** *(Hajlaoui et al. 2022/2023 full-text numeric tables unread due to publisher paywall; OpenAlex abstract reports homogeneous-box tests, heterogeneous generalization, and a remaining optimality gap relative to OR heuristics)*.

---

## 5. Paywalled / Unread Access Ledger

Every relevant 2012–2026 paper whose full PDF could not be legally read from an Open Access copy is recorded below (no numbers fabricated or inferred from paywalled prose):

| Year | Authors & Venue | DOI | Access Status | Verified Metadata / Public Scope |
|---:|---|---|---|---|
| 2026 | Quan, Sun, López-Ibáñez et al., *GECCO 2026* | `10.1145/3795095.3805178` | `UNREAD AS OF 2026-12-09 (ACM retrieval failed; ACM labels OA; Zenodo 19367112 code & supp verified OA)` | Confirmed **0% min-support** (no vertical-support check) via `checker.py` & `solver_utils.py`; `BR0–BR7` greedy only. |
| 2025 | Ma, Zhou, Fang, Xia & Chen, *EURO J. Transp. Logist.* 14:100167 | `10.1016/j.ejtl.2025.100167` | `UNREAD — CLOUDFLARE GATE` *(CC-BY-NC-ND; no non-ScienceDirect mirror; 403 not bypassed)* | 6 practical constraints (incl. CoG balance) on strongly heterogeneous cargo; different problem variant. |
| 2023 | Tian, Zhu, Zhu et al., *Ann. Oper. Res.* | `10.1007/s10479-023-05542-9` | `PAYWALLED / UNREAD` | Two-phase constructive algorithm for single container mix-loading problem. |
| 2022/23 | Hajlaoui, Jaoua & Layeb, *Eng. Optim.* 55(4):668–684 | `10.1080/0305215X.2021.2024177` | `PAYWALLED / UNREAD` *(full OpenAlex abstract verified above)* | Deep RL for SCLP & full-support SCLP; primarily homogeneous tests + generalization; authors report remaining optimality gap vs OR heuristics. |
| 2020 | Araya, Moyano & Sanchez, *EJOR* 286(2):417–431 | `10.1016/j.ejor.2020.03.040` | `PAYWALLED / UNREAD` *(public `Metasolver` README verified)* | Biobjective (volume + profit) CLP with weight limits (`BRwp`, `NMFTA`, `1C`); not single-objective full-support `BR1–BR15`. |
| 2017 | Araya, Guerrero & Nuñez, *COR* 82:27–35 | `10.1016/j.cor.2017.01.002` | `PAYWALLED / UNREAD` *(prose)*; **RAW TABLES VERIFIED OA** | All 1,600 raw `30s`/`150s` results verified cell-by-cell (`0` diffs across two public sources). |
| 2016 | Ramos, Oliveira, Gonçalves & Lopes, *Transp. Res. Part B* | `10.1016/j.trb.2016.06.003` | `PAYWALLED / UNREAD` | Static mechanical equilibrium stability (not pure 100% bottom-face support). |
| 2014 | Araya & Riff, *COR* 43:100–107 | `10.1016/j.cor.2013.09.003` | `PAYWALLED / UNREAD` *(full-support table)* | Unsupported `BSG-500s` corroborated via Guesser '26 Table 6.4 (`BR1–15 = 95.40%`). |
| 2012 | Zhu & Lim, *EJOR* 222:408–417; Zhu et al., *Appl. Intell.* 37:431–445 | `10.1016/j.ejor.2012.04.036`, `10.1007/s10489-012-0337-0` | `PAYWALLED / UNREAD` *(full-support tables)* | Unsupported `500s` corroborated via Guesser '26 Table 6.4 (`ZL-12 = 94.98%`, `ZE-12 = 94.59%`). |
