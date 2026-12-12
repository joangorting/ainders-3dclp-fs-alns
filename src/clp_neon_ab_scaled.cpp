// Track B Unified A+B Synthesis Engine: `clp_neon_ab`
// Pure C++17 single-thread Full-Support 3D Container Loading Problem (3D-CLP) Solver
//
// Synthesis Architecture (strictly <= 28.0s native / 30.0s hard wall, 100% exact integer verified):
//   Phase 1 (Angle A Constructive Engine, ~12-16s with IMMEDIATE early handoff on beam exhaustion):
//     - Exact-Height-Bucketed & Ceiling-Targeted Sound-Z-Stack FS-Deck GPB (plus near-height X/Y
//       enrichment for low-K / Wave-3 diversity).
//     - Ceiling-Closure & Deck-Preserving Near-Contact (CS_p, p=0.04) Evaluator with theorem-gated
//       exact post-consumption 640-bit 1D knapsack V_loss & last-space scarcity urgency.
//     - Elite-Path-Guided Iterative-Widening BSG (Wave 0) + 3 Adaptive Dual Shadow-Price Waves
//       (volume-aware dual updates on low-K, count-stranded dual updates on high-K).
//   Phase 2 (Angle B Gravity-Consistent Box-Level ALNS + Angle A Exact Residual-Cavity B&B,
//            remaining budget up to 28.0s, minimum ~12s, up to ~22s on early handoff!):
//     - Initial Exact DFS B&B Void Closure + DAG-Leaf Micro-Swap Polish on Phase 1 elites.
//     - Exact Support-DAG Upward Transitive Closure + Exact Box-Level Z-Plane Space Reconstruction.
//     - 6 Gravity-Consistent ALNS Destroy Operators:
//       D1_ceil_headspace, D2_void_cavity, D3_x_slice_shift (+ rigid compaction & mirroring),
//       D4_y_slice_shift (+ rigid compaction & mirroring), D5_z_deck_peel, D6_lowdens_tower.
//     - Cavity-fit-filtered residual GPB + Hybrid Structural/VCS Elite-Path BSG Repair +
//       Exact Residual-Cavity DFS B&B completion + plateau/SA acceptance & elite restarts.
//     - Built-in exact 2D slab-sweep full-support verifier guards EVERY accepted solution.

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <numeric>
#include <queue>
#include <random>
#include <sstream>
#include <string>
#include <sys/resource.h>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

using Clock = std::chrono::steady_clock;
using TimePoint = Clock::time_point;

static inline double elapsed_sec(TimePoint t0) {
    return std::chrono::duration<double>(Clock::now() - t0).count();
}

static inline double get_process_cpu_sec() {
    struct rusage ru {};
    getrusage(RUSAGE_SELF, &ru);
    return double(ru.ru_utime.tv_sec) + double(ru.ru_utime.tv_usec) * 1e-6 +
           double(ru.ru_stime.tv_sec) + double(ru.ru_stime.tv_usec) * 1e-6;
}

static inline uint64_t splitmix64(uint64_t x) {
    x += 0x9e3779b97f4a7c15ULL;
    x = (x ^ (x >> 30)) * 0xbf58476d1ce4e5b9ULL;
    x = (x ^ (x >> 27)) * 0x94d049bb133111ebULL;
    return x ^ (x >> 31);
}

// ============================================================================
// Core Data Structures
// ============================================================================

struct ItemType {
    int id = 0;
    int dims[3]{};
    int flags[3]{};
    int demand = 0;
    int64_t vol = 0;
    std::vector<std::array<int, 3>> orientations;
};

struct Instance {
    int inst_idx = 0;
    int L = 0, W = 0, H = 0;
    int64_t container_vol = 0;
    int64_t total_item_vol = 0;
    double avg_item_vol = 1.0;
    std::vector<ItemType> items;
    std::unordered_map<int, int> id_to_idx;
    std::vector<std::vector<int>> item_sx, item_sy, item_sz;
    std::vector<int> item_min_dx, item_min_dy, item_min_dz;
    std::vector<double> static_hardness;
};

struct Box {
    int type_idx = 0;
    int type_id = 0;
    int16_t x = 0, y = 0, z = 0;
    int16_t dx = 0, dy = 0, dz = 0;
    inline int x2() const { return int(x) + int(dx); }
    inline int y2() const { return int(y) + int(dy); }
    inline int z2() const { return int(z) + int(dz); }
    inline int64_t vol() const { return int64_t(dx) * int64_t(dy) * int64_t(dz); }
};

struct SubBox {
    int16_t type_idx = 0;
    int16_t x = 0, y = 0, z = 0;
    int16_t dx = 0, dy = 0, dz = 0;
};

struct Block {
    int dx = 0, dy = 0, dz = 0;
    int ax = 0, ay = 0; // guaranteed 100% solid flat top [0..ax] x [0..ay] at z = dz
    int64_t box_vol = 0;
    int64_t bb_vol = 0;
    double fill = 1.0;
    int n_boxes = 0;
    bool is_single = false;
    uint64_t demand_hash = 0;
    std::vector<std::pair<int16_t, int16_t>> types;
    std::vector<SubBox> boxes;
};

struct BlockMeta {
    int16_t dx, dy, dz;
    int16_t ax, ay;
    uint16_t n_types;
    uint16_t n_boxes;
    uint32_t type_offset;
    int64_t box_vol;
    int64_t bb_vol;
    float fill;
    float nbox_pow;   // precomputed (1.0 / n_boxes)^0.20
    float top_ratio;  // (ax * ay) / (dx * dy)
    float dual_vol;   // precomputed wave-specific dual-weighted volume
};

struct BlockLibrary {
    std::vector<BlockMeta> meta;
    std::vector<int16_t> type_ids;
    std::vector<int16_t> type_cnts;
    std::vector<std::vector<SubBox>> boxes;

    void update_dual_volumes(const Instance& inst, const std::vector<double>& dual_w) {
        const size_t nb = meta.size();
        for (size_t bi = 0; bi < nb; ++bi) {
            BlockMeta& m = meta[bi];
            double dv = 0.0;
            uint32_t off = m.type_offset;
            for (uint16_t k = 0; k < m.n_types; ++k) {
                int tid = type_ids[off + k];
                int cnt = type_cnts[off + k];
                dv += double(cnt) * double(inst.items[tid].vol) * dual_w[tid];
            }
            m.dual_vol = static_cast<float>(dv);
        }
    }
};

struct Space {
    int16_t x1, y1, z1;
    int16_t x2, y2, z2;
    inline int dx() const { return int(x2) - int(x1); }
    inline int dy() const { return int(y2) - int(y1); }
    inline int dz() const { return int(z2) - int(z1); }
    inline int64_t vol() const { return int64_t(dx()) * int64_t(dy()) * int64_t(dz()); }
    inline int min_dim() const { return std::min({dx(), dy(), dz()}); }
};

struct PlacedCuboid {
    int16_t x1, y1, z1;
    int16_t x2, y2, z2;
    int16_t ax, ay;
};

struct PlacedBlockStep {
    int block_idx;
    int16_t ox, oy, oz;
};

struct Solution {
    int64_t vol = 0;
    std::vector<Box> boxes;
    std::vector<int> rem;
    uint64_t hash = 0;
};

// ============================================================================
// Instance Loader & Hashing
// ============================================================================

void build_orientations(ItemType& it) {
    it.orientations.clear();
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            if (j == i) continue;
            int k = 3 - i - j;
            if (it.flags[k] != 1) continue;
            std::array<int, 3> o{it.dims[i], it.dims[j], it.dims[k]};
            if (std::find(it.orientations.begin(), it.orientations.end(), o) == it.orientations.end()) {
                it.orientations.push_back(o);
            }
        }
    }
}

bool load_br_instance(const std::string& path, int inst_index, Instance& inst, std::string& err) {
    std::ifstream in(path);
    if (!in) { err = "Cannot open file: " + path; return false; }
    std::vector<std::string> lines;
    std::string ln;
    while (std::getline(in, ln)) {
        bool ws = true;
        for (char c : ln) {
            if (!std::isspace(static_cast<unsigned char>(c))) { ws = false; break; }
        }
        if (!ws) lines.push_back(ln);
    }
    if (lines.empty()) { err = "Empty file"; return false; }

    int n_inst = std::stoi(lines[0]);
    if (inst_index < 1 || inst_index > n_inst) { err = "Instance index out of range"; return false; }

    size_t pos = 1;
    for (int cur = 1; cur <= n_inst; ++cur) {
        if (pos + 2 >= lines.size()) { err = "Unexpected EOF"; return false; }
        std::istringstream hs(lines[pos]);
        int idx_val = 0, seed_val = 0;
        hs >> idx_val >> seed_val;
        std::istringstream cs(lines[pos + 1]);
        int L = 0, W = 0, H = 0;
        cs >> L >> W >> H;
        int K = std::stoi(lines[pos + 2]);
        if (pos + 2 + size_t(K) >= lines.size()) { err = "Unexpected EOF reading items"; return false; }
        if (cur == inst_index) {
            inst = Instance{};
            inst.inst_idx = inst_index;
            inst.L = L; inst.W = W; inst.H = H;
            inst.container_vol = int64_t(L) * W * H;
            inst.total_item_vol = 0;
            inst.items.resize(K);
            inst.item_sx.resize(K);
            inst.item_sy.resize(K);
            inst.item_sz.resize(K);
            inst.item_min_dx.assign(K, L + 1);
            inst.item_min_dy.assign(K, W + 1);
            inst.item_min_dz.assign(K, H + 1);
            inst.static_hardness.assign(K, 1.0);

            int64_t total_boxes = 0;
            for (int j = 0; j < K; ++j) {
                std::istringstream is(lines[pos + 3 + j]);
                ItemType& it = inst.items[j];
                is >> it.id >> it.dims[0] >> it.flags[0] >> it.dims[1] >> it.flags[1]
                   >> it.dims[2] >> it.flags[2] >> it.demand;
                it.vol = int64_t(it.dims[0]) * it.dims[1] * it.dims[2];
                inst.total_item_vol += it.vol * it.demand;
                inst.id_to_idx[it.id] = j;
                total_boxes += it.demand;
                build_orientations(it);
                for (const auto& o : it.orientations) {
                    if (std::find(inst.item_sx[j].begin(), inst.item_sx[j].end(), o[0]) == inst.item_sx[j].end())
                        inst.item_sx[j].push_back(o[0]);
                    if (std::find(inst.item_sy[j].begin(), inst.item_sy[j].end(), o[1]) == inst.item_sy[j].end())
                        inst.item_sy[j].push_back(o[1]);
                    if (std::find(inst.item_sz[j].begin(), inst.item_sz[j].end(), o[2]) == inst.item_sz[j].end())
                        inst.item_sz[j].push_back(o[2]);
                    inst.item_min_dx[j] = std::min(inst.item_min_dx[j], o[0]);
                    inst.item_min_dy[j] = std::min(inst.item_min_dy[j], o[1]);
                    inst.item_min_dz[j] = std::min(inst.item_min_dz[j], o[2]);
                }
            }
            inst.avg_item_vol = (total_boxes > 0) ? (double(inst.total_item_vol) / double(total_boxes)) : 1.0;

            double wsum = 0.0, vsum = 0.0;
            for (int j = 0; j < K; ++j) {
                const auto& it = inst.items[j];
                double rel_vol = std::max(0.25, double(it.vol) / inst.avg_item_vol);
                double rot_pen = 1.0 + 0.12 * std::max(0.0, 6.0 - double(it.orientations.size())) / 5.0;
                double h = std::pow(rel_vol, 0.08) * rot_pen;
                inst.static_hardness[j] = h;
                wsum += h * double(it.vol) * double(it.demand);
                vsum += double(it.vol) * double(it.demand);
            }
            double scale = (wsum > 0.0) ? (vsum / wsum) : 1.0;
            for (int j = 0; j < K; ++j) inst.static_hardness[j] *= scale;
            return true;
        }
        pos += 3 + size_t(K);
    }
    err = "Instance not found";
    return false;
}

uint64_t hash_boxes(const std::vector<Box>& boxes) {
    uint64_t h = 0x9e3779b97f4a7c15ULL;
    for (const auto& b : boxes) {
        uint64_t v = (uint64_t(uint16_t(b.type_idx)) << 48) ^
                     (uint64_t(uint16_t(b.x)) << 36) ^
                     (uint64_t(uint16_t(b.y)) << 24) ^
                     (uint64_t(uint16_t(b.z)) << 12) ^
                     uint64_t((b.dx * 131 + b.dy * 17 + b.dz) & 0xFFF);
        h ^= splitmix64(v);
    }
    return h;
}

std::vector<int> compute_rem_from_boxes(const Instance& inst, const std::vector<Box>& boxes) {
    std::vector<int> rem(inst.items.size());
    for (size_t i = 0; i < inst.items.size(); ++i) rem[i] = inst.items[i].demand;
    for (const auto& b : boxes) rem[b.type_idx] -= 1;
    return rem;
}

// ============================================================================
// Exact Built-In Integer Geometry & 2D Slab-Sweep Full-Support Verifier
// ============================================================================

struct Rect2D {
    int16_t x1, y1, x2, y2;
};

bool base_fully_covered(int x0, int y0, int x1, int y1, const std::vector<std::array<int, 4>>& surfaces) {
    std::vector<std::array<int, 4>> clips;
    clips.reserve(surfaces.size());
    std::vector<int> cuts;
    cuts.reserve(surfaces.size() * 2 + 2);
    cuts.push_back(x0);
    cuts.push_back(x1);
    for (const auto& s : surfaces) {
        if (s[0] < x1 && s[2] > x0 && s[1] < y1 && s[3] > y0) {
            int cx0 = std::max(x0, s[0]), cy0 = std::max(y0, s[1]);
            int cx1 = std::min(x1, s[2]), cy1 = std::min(y1, s[3]);
            clips.push_back({cx0, cy0, cx1, cy1});
            cuts.push_back(cx0);
            cuts.push_back(cx1);
        }
    }
    if (clips.empty()) return false;
    std::sort(cuts.begin(), cuts.end());
    cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());

    std::vector<std::pair<int, int>> segs;
    segs.reserve(clips.size());
    for (size_t i = 0; i + 1 < cuts.size(); ++i) {
        int left = cuts[i], right = cuts[i + 1];
        if (left >= right) continue;
        segs.clear();
        for (const auto& c : clips) {
            if (c[0] <= left && c[2] >= right) segs.emplace_back(c[1], c[3]);
        }
        if (segs.empty()) return false;
        std::sort(segs.begin(), segs.end());
        int reach = y0;
        for (const auto& [lo, hi] : segs) {
            if (lo > reach) break;
            if (hi > reach) reach = hi;
        }
        if (reach < y1) return false;
    }
    return true;
}

bool verify_packing_exact(const Instance& inst, const std::vector<Box>& boxes,
                          int64_t* out_vol = nullptr, std::string* out_err = nullptr) {
    const int K = static_cast<int>(inst.items.size());
    std::vector<int> counts(K, 0);
    int64_t total_vol = 0;

    std::unordered_map<int, std::vector<std::array<int, 4>>> tops;
    tops.reserve(32);

    for (const auto& b : boxes) {
        if (b.type_idx < 0 || b.type_idx >= K) {
            if (out_err) *out_err = "unknown_type";
            return false;
        }
        const auto& it = inst.items[b.type_idx];
        if (b.type_id != it.id) {
            if (out_err) *out_err = "type_id_mismatch";
            return false;
        }
        bool ok_ori = false;
        for (const auto& o : it.orientations) {
            if (o[0] == b.dx && o[1] == b.dy && o[2] == b.dz) { ok_ori = true; break; }
        }
        if (!ok_ori) {
            if (out_err) *out_err = "orientation";
            return false;
        }
        if (++counts[b.type_idx] > it.demand) {
            if (out_err) *out_err = "demand";
            return false;
        }
        if (b.x < 0 || b.y < 0 || b.z < 0 || b.x2() > inst.L || b.y2() > inst.W || b.z2() > inst.H) {
            if (out_err) *out_err = "bounds";
            return false;
        }
        total_vol += b.vol();
        tops[b.z2()].push_back({int(b.x), int(b.y), b.x2(), b.y2()});
    }

    std::vector<int> ord(boxes.size());
    std::iota(ord.begin(), ord.end(), 0);
    std::sort(ord.begin(), ord.end(), [&](int a, int b) {
        if (boxes[a].x != boxes[b].x) return boxes[a].x < boxes[b].x;
        return boxes[a].y < boxes[b].y;
    });
    std::vector<int> active;
    active.reserve(boxes.size());
    for (int idx : ord) {
        const auto& a = boxes[idx];
        size_t w = 0;
        for (size_t i = 0; i < active.size(); ++i) {
            const auto& b = boxes[active[i]];
            if (b.x2() > a.x) {
                if (!(a.y2() <= b.y || b.y2() <= a.y || a.z2() <= b.z || b.z2() <= a.z)) {
                    if (out_err) *out_err = "overlap";
                    return false;
                }
                active[w++] = active[i];
            }
        }
        active.resize(w);
        active.push_back(idx);

        if (a.z > 0) {
            auto it_t = tops.find(int(a.z));
            if (it_t == tops.end() || !base_fully_covered(a.x, a.y, a.x2(), a.y2(), it_t->second)) {
                if (out_err) *out_err = "support";
                return false;
            }
        }
    }

    if (out_vol) *out_vol = total_vol;
    return true;
}

// ============================================================================
// Support-DAG Construction & Upward Transitive Closure (Angle B Pillar)
// ============================================================================

struct SupportDAG {
    std::vector<std::vector<int>> above;
    std::vector<int> out_deg;
};

SupportDAG build_support_dag(const std::vector<Box>& boxes) {
    const int n = static_cast<int>(boxes.size());
    SupportDAG dag;
    dag.above.resize(n);
    dag.out_deg.assign(n, 0);

    std::unordered_map<int, std::vector<int>> by_z;
    by_z.reserve(32);
    for (int i = 0; i < n; ++i) {
        if (boxes[i].z > 0) by_z[int(boxes[i].z)].push_back(i);
    }
    for (int j = 0; j < n; ++j) {
        auto it = by_z.find(boxes[j].z2());
        if (it == by_z.end()) continue;
        const auto& bj = boxes[j];
        int jx2 = bj.x2(), jy2 = bj.y2();
        for (int i : it->second) {
            const auto& bi = boxes[i];
            if (bi.x < jx2 && bj.x < bi.x2() && bi.y < jy2 && bj.y < bi.y2()) {
                dag.above[j].push_back(i);
                dag.out_deg[j]++;
            }
        }
    }
    return dag;
}

void close_support_dag(const SupportDAG& dag, std::vector<uint8_t>& removed) {
    std::queue<int> q;
    const int n = static_cast<int>(removed.size());
    for (int i = 0; i < n; ++i) {
        if (removed[i]) q.push(i);
    }
    while (!q.empty()) {
        int u = q.front();
        q.pop();
        for (int v : dag.above[u]) {
            if (!removed[v]) {
                removed[v] = 1;
                q.push(v);
            }
        }
    }
}

// ============================================================================
// 640-Bit Exact 1D Axis Knapsack + Theorem-Gated Post-Fit (Angle A Pillar)
// ============================================================================

struct Bitset640 {
    uint64_t w[10]{};
    inline void reset_zero(int max_lim = 639) {
        int mw = (max_lim >> 6) + 1;
        for (int i = 0; i < mw; ++i) w[i] = 0ULL;
        w[0] = 1ULL;
    }
    inline void shift_or(int s, int max_lim) {
        if (s <= 0 || s > max_lim) return;
        int word_shift = s >> 6;
        int bit_shift = s & 63;
        int max_word = max_lim >> 6;
        if (bit_shift == 0) {
            for (int i = max_word; i >= word_shift; --i) w[i] |= w[i - word_shift];
        } else {
            int inv_shift = 64 - bit_shift;
            for (int i = max_word; i > word_shift; --i) {
                w[i] |= (w[i - word_shift] << bit_shift) | (w[i - word_shift - 1] >> inv_shift);
            }
            w[word_shift] |= (w[0] << bit_shift);
        }
    }
    inline int max_fit(int cap) const {
        if (cap <= 0) return 0;
        if (cap >= 639) cap = 639;
        int wi = cap >> 6;
        int bi = cap & 63;
        uint64_t mask = (bi == 63) ? ~0ULL : ((1ULL << (bi + 1)) - 1ULL);
        uint64_t v = w[wi] & mask;
        if (v) return (wi << 6) + (63 - __builtin_clzll(v));
        for (int i = wi - 1; i >= 0; --i) {
            if (w[i]) return (i << 6) + (63 - __builtin_clzll(w[i]));
        }
        return 0;
    }
};

struct AxisKnapsack {
    Bitset640 bx, by, bz;
    int maxL = 0, maxW = 0, maxH = 0;
    std::vector<int> active_types;

    void build(const Instance& inst, const std::vector<int>& rem) {
        maxL = std::min(inst.L, 639);
        maxW = std::min(inst.W, 639);
        maxH = std::min(inst.H, 639);
        bx.reset_zero(maxL); by.reset_zero(maxW); bz.reset_zero(maxH);
        active_types.clear();
        const int K = static_cast<int>(inst.items.size());
        for (int t = 0; t < K; ++t) {
            int cnt = rem[t];
            if (cnt <= 0) continue;
            active_types.push_back(t);
            const auto& sx = inst.item_sx[t];
            const auto& sy = inst.item_sy[t];
            const auto& sz = inst.item_sz[t];
            int k = 1, rem_c = cnt;
            while (rem_c > 0) {
                int take = std::min(k, rem_c);
                for (int d : sx) bx.shift_or(take * d, maxL);
                for (int d : sy) by.shift_or(take * d, maxW);
                for (int d : sz) bz.shift_or(take * d, maxH);
                rem_c -= take;
                k <<= 1;
            }
        }
    }

    inline int exact_post_fit_axis(const Instance& inst, const BlockLibrary& lib, int bi,
                                   const std::vector<int>& rem, int axis, int cap, int pre_fit) const {
        if (cap <= 0 || pre_fit <= 0) return 0;
        const BlockMeta& bm = lib.meta[bi];
        const auto& min_d = (axis == 0) ? inst.item_min_dx : ((axis == 1) ? inst.item_min_dy : inst.item_min_dz);

        bool dirty = false;
        uint32_t off = bm.type_offset;
        for (uint16_t k = 0; k < bm.n_types; ++k) {
            int tid = lib.type_ids[off + k];
            int md = min_d[tid];
            if (md > cap) continue;
            int rem_after = rem[tid] - lib.type_cnts[off + k];
            if (int64_t(rem_after) * md < cap) {
                dirty = true;
                break;
            }
        }
        if (!dirty) return pre_fit;

        int clim = std::min(cap, 639);
        Bitset640 b;
        b.reset_zero(clim);
        const auto& dim_lists = (axis == 0) ? inst.item_sx : ((axis == 1) ? inst.item_sy : inst.item_sz);
        for (int t : active_types) {
            if (min_d[t] > clim) continue;
            int cnt = rem[t];
            for (uint16_t k = 0; k < bm.n_types; ++k) {
                if (lib.type_ids[off + k] == t) { cnt -= lib.type_cnts[off + k]; break; }
            }
            if (cnt <= 0) continue;
            int max_need = clim / min_d[t];
            if (cnt > max_need) cnt = max_need;
            const auto& sd = dim_lists[t];
            int k = 1, rc = cnt;
            while (rc > 0) {
                int take = std::min(k, rc);
                for (int d : sd) {
                    int s = take * d;
                    if (s <= clim) b.shift_or(s, clim);
                }
                rc -= take;
                k <<= 1;
            }
        }
        return b.max_fit(clim);
    }
};

inline void min_remaining_dims(const Instance& inst, const std::vector<int>& rem,
                               int& mdx, int& mdy, int& mdz) {
    mdx = inst.L + 1; mdy = inst.W + 1; mdz = inst.H + 1;
    const size_t K = inst.items.size();
    for (size_t t = 0; t < K; ++t) {
        if (rem[t] <= 0) continue;
        if (inst.item_min_dx[t] < mdx) mdx = inst.item_min_dx[t];
        if (inst.item_min_dy[t] < mdy) mdy = inst.item_min_dy[t];
        if (inst.item_min_dz[t] < mdz) mdz = inst.item_min_dz[t];
    }
}

inline bool block_available(const BlockLibrary& lib, int bi, const std::vector<int>& rem) {
    const auto& m = lib.meta[bi];
    uint32_t off = m.type_offset;
    for (uint16_t k = 0; k < m.n_types; ++k) {
        if (rem[lib.type_ids[off + k]] < lib.type_cnts[off + k]) return false;
    }
    return true;
}

inline void consume_block(const BlockLibrary& lib, int bi, std::vector<int>& rem) {
    const auto& m = lib.meta[bi];
    uint32_t off = m.type_offset;
    for (uint16_t k = 0; k < m.n_types; ++k) rem[lib.type_ids[off + k]] -= lib.type_cnts[off + k];
}

// ============================================================================
// Unified Maximal Full-Support Space Engine (Fast-Path + Exact Z-Plane Rebuild)
// ============================================================================

void prune_dominated_spaces(std::vector<Space>& spaces) {
    if (spaces.size() <= 1) return;
    std::sort(spaces.begin(), spaces.end(), [](const Space& a, const Space& b) {
        return a.vol() > b.vol();
    });
    size_t write = 0;
    for (size_t i = 0; i < spaces.size(); ++i) {
        const auto& a = spaces[i];
        bool dominated = false;
        for (size_t j = 0; j < write; ++j) {
            const auto& b = spaces[j];
            if (b.z1 == a.z1 &&
                b.x1 <= a.x1 && a.x2 <= b.x2 &&
                b.y1 <= a.y1 && a.y2 <= b.y2 &&
                a.z2 <= b.z2) {
                dominated = true;
                break;
            }
        }
        if (!dominated) {
            if (write != i) spaces[write] = a;
            ++write;
        }
    }
    spaces.resize(write);
}

void subtract_cuboid_fs(std::vector<Space>& spaces, int px1, int py1, int pz1, int px2, int py2, int pz2,
                        int mdx, int mdy, int mdz) {
    static std::vector<Space> next_spaces;
    next_spaces.clear();
    if (next_spaces.capacity() < spaces.size() + 16) next_spaces.reserve(spaces.size() + 16);

    for (const auto& s : spaces) {
        if (px2 <= s.x1 || s.x2 <= px1 || py2 <= s.y1 || s.y2 <= py1 || pz2 <= s.z1 || s.z2 <= pz1) {
            if (s.dx() >= mdx && s.dy() >= mdy && s.dz() >= mdz) next_spaces.push_back(s);
            continue;
        }
        if (px1 > s.x1 && (px1 - s.x1) >= mdx && s.dy() >= mdy && s.dz() >= mdz)
            next_spaces.push_back({s.x1, s.y1, s.z1, int16_t(px1), s.y2, s.z2});
        if (px2 < s.x2 && (s.x2 - px2) >= mdx && s.dy() >= mdy && s.dz() >= mdz)
            next_spaces.push_back({int16_t(px2), s.y1, s.z1, s.x2, s.y2, s.z2});
        if (py1 > s.y1 && s.dx() >= mdx && (py1 - s.y1) >= mdy && s.dz() >= mdz)
            next_spaces.push_back({s.x1, s.y1, s.z1, s.x2, int16_t(py1), s.z2});
        if (py2 < s.y2 && s.dx() >= mdx && (s.y2 - py2) >= mdy && s.dz() >= mdz)
            next_spaces.push_back({s.x1, int16_t(py2), s.z1, s.x2, s.y2, s.z2});
        if (pz1 > s.z1 && s.dx() >= mdx && s.dy() >= mdy && (pz1 - s.z1) >= mdz)
            next_spaces.push_back({s.x1, s.y1, s.z1, s.x2, s.y2, int16_t(pz1)});
    }

    prune_dominated_spaces(next_spaces);
    spaces.assign(next_spaces.begin(), next_spaces.end());
}

void extract_maximal_2d_rects(const std::vector<Rect2D>& support_rects,
                              const std::vector<Rect2D>& blocker_rects,
                              int mdx, int mdy,
                              std::vector<Rect2D>& out_rects) {
    out_rects.clear();
    if (support_rects.empty()) return;

    if (support_rects.size() == 1 && blocker_rects.empty()) {
        const auto& r = support_rects[0];
        if (r.x2 - r.x1 >= mdx && r.y2 - r.y1 >= mdy) out_rects.push_back(r);
        return;
    }

    static std::vector<int16_t> xs, ys;
    xs.clear(); ys.clear();
    for (const auto& r : support_rects) { xs.push_back(r.x1); xs.push_back(r.x2); ys.push_back(r.y1); ys.push_back(r.y2); }
    for (const auto& r : blocker_rects) { xs.push_back(r.x1); xs.push_back(r.x2); ys.push_back(r.y1); ys.push_back(r.y2); }
    std::sort(xs.begin(), xs.end());
    xs.erase(std::unique(xs.begin(), xs.end()), xs.end());
    std::sort(ys.begin(), ys.end());
    ys.erase(std::unique(ys.begin(), ys.end()), ys.end());

    const int nx = static_cast<int>(xs.size()) - 1;
    const int ny = static_cast<int>(ys.size()) - 1;
    if (nx <= 0 || ny <= 0) return;

    static std::vector<uint8_t> grid;
    grid.assign(size_t(nx) * ny, 0);
    auto fill_rects = [&](const std::vector<Rect2D>& rs, uint8_t val) {
        for (const auto& r : rs) {
            int ix1 = static_cast<int>(std::lower_bound(xs.begin(), xs.end(), r.x1) - xs.begin());
            int ix2 = static_cast<int>(std::lower_bound(xs.begin(), xs.end(), r.x2) - xs.begin());
            int iy1 = static_cast<int>(std::lower_bound(ys.begin(), ys.end(), r.y1) - ys.begin());
            int iy2 = static_cast<int>(std::lower_bound(ys.begin(), ys.end(), r.y2) - ys.begin());
            for (int ix = ix1; ix < ix2; ++ix)
                for (int iy = iy1; iy < iy2; ++iy)
                    grid[size_t(ix) * ny + iy] = val;
        }
    };
    fill_rects(support_rects, 1);
    fill_rects(blocker_rects, 0);

    static std::vector<int> h;
    h.assign(ny, 0);
    for (int ix = 0; ix < nx; ++ix) {
        for (int iy = 0; iy < ny; ++iy) h[iy] = grid[size_t(ix) * ny + iy] ? (h[iy] + 1) : 0;
        for (int iy = 0; iy < ny; ++iy) {
            int hh = h[iy];
            if (hh == 0) continue;
            int L = iy;
            while (L > 0 && h[L - 1] >= hh) --L;
            bool dup = false;
            for (int c = L; c < iy; ++c) {
                if (h[c] == hh) { dup = true; break; }
            }
            if (dup) continue;
            int R = iy;
            while (R + 1 < ny && h[R + 1] >= hh) ++R;

            bool ext_down = false;
            if (ix + 1 < nx) {
                ext_down = true;
                for (int c = L; c <= R; ++c) {
                    if (!grid[size_t(ix + 1) * ny + c]) { ext_down = false; break; }
                }
            }
            if (ext_down) continue;
            int16_t rx1 = xs[ix - hh + 1], rx2 = xs[ix + 1];
            int16_t ry1 = ys[L], ry2 = ys[R + 1];
            if (rx2 - rx1 >= mdx && ry2 - ry1 >= mdy) {
                out_rects.push_back({rx1, ry1, rx2, ry2});
            }
        }
    }
}

void extract_coplanar_bridged_spaces(const Instance& inst, const std::vector<PlacedCuboid>& placed,
                                     int z_top, int new_x1, int new_y1, int new_x2, int new_y2,
                                     int mdx, int mdy, int mdz,
                                     std::vector<Space>& out_spaces) {
    if (z_top + mdz > inst.H) return;

    static std::vector<Rect2D> rects, blockers, max2d;
    rects.clear();
    blockers.clear();
    bool any_touch = false;

    for (const auto& p : placed) {
        if (p.z2 == z_top && p.ax > 0 && p.ay > 0) {
            int16_t rx1 = p.x1, ry1 = p.y1;
            int16_t rx2 = int16_t(p.x1 + p.ax), ry2 = int16_t(p.y1 + p.ay);
            if (!(rx1 == new_x1 && ry1 == new_y1 && rx2 == new_x2 && ry2 == new_y2)) {
                if (rx1 <= new_x2 && new_x1 <= rx2 && ry1 <= new_y2 && new_y1 <= ry2) {
                    if ((rx1 < new_x2 && new_x1 < rx2) || (ry1 < new_y2 && new_y1 < ry2)) {
                        any_touch = true;
                    }
                }
            }
            rects.push_back({rx1, ry1, rx2, ry2});
        } else if (p.z1 <= z_top && p.z2 > z_top) {
            blockers.push_back({p.x1, p.y1, p.x2, p.y2});
        }
    }
    if (rects.empty()) return;

    std::vector<Space> candidates;
    if (!any_touch && blockers.empty()) {
        if (new_x2 - new_x1 >= mdx && new_y2 - new_y1 >= mdy) {
            candidates.push_back({int16_t(new_x1), int16_t(new_y1), int16_t(z_top),
                                  int16_t(new_x2), int16_t(new_y2), int16_t(inst.H)});
        }
    } else if (!any_touch) {
        static std::vector<Rect2D> single_r;
        single_r.assign(1, {int16_t(new_x1), int16_t(new_y1), int16_t(new_x2), int16_t(new_y2)});
        extract_maximal_2d_rects(single_r, blockers, mdx, mdy, max2d);
        for (const auto& r : max2d) {
            candidates.push_back({r.x1, r.y1, int16_t(z_top), r.x2, r.y2, int16_t(inst.H)});
        }
    } else {
        extract_maximal_2d_rects(rects, blockers, mdx, mdy, max2d);
        for (const auto& r : max2d) {
            if (r.x1 < new_x2 && new_x1 < r.x2 && r.y1 < new_y2 && new_y1 < r.y2) {
                candidates.push_back({r.x1, r.y1, int16_t(z_top), r.x2, r.y2, int16_t(inst.H)});
            }
        }
    }

    if (candidates.empty()) return;
    for (const auto& p : placed) {
        if (p.z1 > z_top) {
            subtract_cuboid_fs(candidates, p.x1, p.y1, p.z1, p.x2, p.y2, p.z2, mdx, mdy, mdz);
            if (candidates.empty()) break;
        }
    }
    for (const auto& c : candidates) out_spaces.push_back(c);
}

void update_spaces_fs(const Instance& inst, std::vector<Space>& spaces,
                      std::vector<PlacedCuboid>& placed,
                      int dx, int dy, int dz, int ax, int ay,
                      int ox, int oy, int oz, int mdx, int mdy, int mdz) {
    int px2 = ox + dx, py2 = oy + dy, pz2 = oz + dz;
    placed.push_back({int16_t(ox), int16_t(oy), int16_t(oz),
                      int16_t(px2), int16_t(py2), int16_t(pz2),
                      int16_t(ax), int16_t(ay)});
    subtract_cuboid_fs(spaces, ox, oy, oz, px2, py2, pz2, mdx, mdy, mdz);
    if (ax > 0 && ay > 0 && pz2 + mdz <= inst.H) {
        extract_coplanar_bridged_spaces(inst, placed, pz2, ox, oy, ox + ax, oy + ay,
                                        mdx, mdy, mdz, spaces);
        prune_dominated_spaces(spaces);
    }
}

void rebuild_exact_spaces_from_boxes(const Instance& inst,
                                     const std::vector<Box>& kept,
                                     int mdx, int mdy, int mdz,
                                     std::vector<Space>& out_spaces,
                                     std::vector<PlacedCuboid>& out_placed) {
    out_spaces.clear();
    out_placed.clear();
    out_placed.reserve(kept.size() + 32);
    for (const auto& b : kept) {
        out_placed.push_back({b.x, b.y, b.z, int16_t(b.x2()), int16_t(b.y2()), int16_t(b.z2()), b.dx, b.dy});
    }
    if (mdx > inst.L || mdy > inst.W || mdz > inst.H) return;

    std::vector<int> z_planes;
    z_planes.reserve(kept.size() + 1);
    z_planes.push_back(0);
    for (const auto& b : kept) {
        int zt = b.z2();
        if (zt + mdz <= inst.H) z_planes.push_back(zt);
    }
    std::sort(z_planes.begin(), z_planes.end());
    z_planes.erase(std::unique(z_planes.begin(), z_planes.end()), z_planes.end());

    std::vector<Rect2D> supp, block, max2d;
    supp.reserve(32); block.reserve(32); max2d.reserve(32);

    for (int z : z_planes) {
        supp.clear();
        block.clear();
        if (z == 0) {
            supp.push_back({0, 0, int16_t(inst.L), int16_t(inst.W)});
        } else {
            for (const auto& b : kept) {
                if (b.z2() == z) supp.push_back({b.x, b.y, int16_t(b.x2()), int16_t(b.y2())});
            }
        }
        if (supp.empty()) continue;

        for (const auto& b : kept) {
            if (b.z <= z && b.z2() > z) {
                block.push_back({b.x, b.y, int16_t(b.x2()), int16_t(b.y2())});
            }
        }

        extract_maximal_2d_rects(supp, block, mdx, mdy, max2d);
        if (max2d.empty()) continue;

        std::vector<Space> plane_spaces;
        plane_spaces.reserve(max2d.size());
        for (const auto& r : max2d) {
            plane_spaces.push_back({r.x1, r.y1, int16_t(z), r.x2, r.y2, int16_t(inst.H)});
        }
        for (const auto& b : kept) {
            if (b.z > z) {
                subtract_cuboid_fs(plane_spaces, b.x, b.y, b.z, b.x2(), b.y2(), b.z2(), mdx, mdy, mdz);
                if (plane_spaces.empty()) break;
            }
        }
        for (const auto& sp : plane_spaces) out_spaces.push_back(sp);
    }
    prune_dominated_spaces(out_spaces);
}

// ============================================================================
// Unified FS-Deck + Cavity-Filtered GPB Block Library Generator
// ============================================================================

uint64_t compute_demand_hash(const std::vector<std::pair<int16_t, int16_t>>& types) {
    uint64_t h = 0x517cc1b727220a95ULL;
    for (const auto& [tid, cnt] : types) {
        h ^= splitmix64((uint64_t(uint16_t(tid)) << 16) | uint64_t(uint16_t(cnt)));
    }
    return h;
}

struct BlockKey {
    int16_t dx, dy, dz;
    int16_t ax, ay;
    uint64_t dhash;
    bool operator==(const BlockKey& o) const {
        return dx == o.dx && dy == o.dy && dz == o.dz && ax == o.ax && ay == o.ay && dhash == o.dhash;
    }
};

struct BlockKeyHash {
    size_t operator()(const BlockKey& k) const noexcept {
        uint64_t x = (uint64_t(uint16_t(k.dx)) << 48) ^
                     (uint64_t(uint16_t(k.dy)) << 32) ^
                     (uint64_t(uint16_t(k.dz)) << 16) ^
                     uint64_t(uint16_t(k.ax) * 131 + uint16_t(k.ay));
        return static_cast<size_t>(splitmix64(x ^ k.dhash));
    }
};

inline bool fits_any_space(const std::vector<Space>* fit_spaces, int dx, int dy, int dz) {
    if (!fit_spaces) return true;
    for (const auto& s : *fit_spaces) {
        if (dx <= s.dx() && dy <= s.dy() && dz <= s.dz()) return true;
    }
    return false;
}

BlockLibrary generate_fs_deck_blocks(const Instance& inst, const std::vector<int>& avail,
                                     double min_fill, int max_blocks, int max_levels,
                                     int max_L = -1, int max_W = -1, int max_H = -1,
                                     const std::vector<Space>* fit_spaces = nullptr,
                                     bool allow_near_height_xy = false,
                                     double min_area_fill = 0.88) {
    if (max_L <= 0) max_L = inst.L;
    if (max_W <= 0) max_W = inst.W;
    if (max_H <= 0) max_H = inst.H;

    std::vector<int> target_hs;
    target_hs.push_back(max_H);
    if (fit_spaces) {
        for (const auto& s : *fit_spaces) {
            if (s.dz() > 0 && s.dz() <= max_H) target_hs.push_back(s.dz());
        }
        std::sort(target_hs.begin(), target_hs.end());
        target_hs.erase(std::unique(target_hs.begin(), target_hs.end()), target_hs.end());
    }
    auto near_target_h = [&](int dz) -> int {
        int best_gap = 1000;
        for (int th : target_hs) {
            if (dz <= th && th - dz < best_gap) best_gap = th - dz;
        }
        return best_gap;
    };

    std::vector<Block> blocks;
    std::unordered_set<BlockKey, BlockKeyHash> seen;
    seen.reserve(size_t(max_blocks) * 2 + 1024);

    auto try_register = [&](Block&& b, std::vector<Block>& dst) -> bool {
        b.demand_hash = compute_demand_hash(b.types);
        BlockKey key{int16_t(b.dx), int16_t(b.dy), int16_t(b.dz),
                     int16_t(b.ax), int16_t(b.ay), b.demand_hash};
        if (!seen.insert(key).second) return false;
        dst.push_back(std::move(b));
        return true;
    };

    const int K = static_cast<int>(inst.items.size());
    const int64_t max_bvol = int64_t(max_L) * max_W * max_H;

    // 1. Single boxes (always kept when fitting)
    for (int t = 0; t < K; ++t) {
        if (avail[t] <= 0) continue;
        for (const auto& o : inst.items[t].orientations) {
            if (o[0] > max_L || o[1] > max_W || o[2] > max_H) continue;
            if (!fits_any_space(fit_spaces, o[0], o[1], o[2])) continue;
            Block b;
            b.dx = o[0]; b.dy = o[1]; b.dz = o[2];
            b.ax = o[0]; b.ay = o[1];
            b.box_vol = int64_t(b.dx) * b.dy * b.dz;
            b.bb_vol = b.box_vol;
            b.fill = 1.0;
            b.n_boxes = 1;
            b.is_single = true;
            b.types.push_back({int16_t(t), int16_t(1)});
            b.boxes.push_back({int16_t(t), 0, 0, 0, int16_t(o[0]), int16_t(o[1]), int16_t(o[2])});
            try_register(std::move(b), blocks);
        }
    }
    const size_t n_single = blocks.size();

    // 2. Homogeneous 100%-fill blocks
    std::vector<Block> homo_core, homo_large;
    for (int t = 0; t < K; ++t) {
        int dem = avail[t];
        if (dem <= 1) continue;
        for (const auto& o : inst.items[t].orientations) {
            if (o[0] > max_L || o[1] > max_W || o[2] > max_H) continue;
            int max_nx = std::min(dem, max_L / o[0]);
            for (int nx = 1; nx <= max_nx; ++nx) {
                int max_ny = std::min(dem / nx, max_W / o[1]);
                for (int ny = 1; ny <= max_ny; ++ny) {
                    int max_nz = std::min(dem / (nx * ny), max_H / o[2]);
                    for (int nz = 1; nz <= max_nz; ++nz) {
                        int cnt = nx * ny * nz;
                        if (cnt <= 1) continue;
                        int bdx = nx * o[0], bdy = ny * o[1], bdz = nz * o[2];
                        if (!fits_any_space(fit_spaces, bdx, bdy, bdz)) continue;
                        Block b;
                        b.dx = bdx; b.dy = bdy; b.dz = bdz;
                        b.ax = b.dx; b.ay = b.dy;
                        b.box_vol = int64_t(cnt) * o[0] * o[1] * o[2];
                        b.bb_vol = b.box_vol;
                        b.fill = 1.0;
                        b.n_boxes = cnt;
                        b.is_single = false;
                        b.types.push_back({int16_t(t), int16_t(cnt)});
                        b.boxes.reserve(cnt);
                        for (int ix = 0; ix < nx; ++ix)
                            for (int iy = 0; iy < ny; ++iy)
                                for (int iz = 0; iz < nz; ++iz)
                                    b.boxes.push_back({int16_t(t), int16_t(ix * o[0]), int16_t(iy * o[1]),
                                                       int16_t(iz * o[2]), int16_t(o[0]), int16_t(o[1]), int16_t(o[2])});
                        bool is_core = (cnt <= 18) || (nx == 1 || ny == 1 || nz == 1) || (near_target_h(bdz) <= 6);
                        if (is_core) try_register(std::move(b), homo_core);
                        else try_register(std::move(b), homo_large);
                    }
                }
            }
        }
    }

    int homo_budget = (max_levels == 0) ? max_blocks
                                        : std::min((K <= 5) ? (max_blocks * 6 / 10) : (max_blocks / 2),
                                                   (K <= 5) ? 5500 : ((K <= 12) ? 4500 : 3200));
    int core_cap = (homo_budget * 2) / 3;
    int large_cap = homo_budget - core_cap;
    auto stratified_trim = [](std::vector<Block>& v, int cap) {
        if (static_cast<int>(v.size()) <= cap) return;
        std::sort(v.begin(), v.end(), [](const Block& a, const Block& b) { return a.box_vol < b.box_vol; });
        std::vector<Block> picked;
        picked.reserve(cap);
        double step = double(v.size()) / double(cap);
        for (int i = 0; i < cap; ++i)
            picked.push_back(std::move(v[std::min(v.size() - 1, size_t(i * step))]));
        v = std::move(picked);
    };
    stratified_trim(homo_core, core_cap);
    stratified_trim(homo_large, large_cap);
    for (auto& hb : homo_core) blocks.push_back(std::move(hb));
    for (auto& hb : homo_large) blocks.push_back(std::move(hb));

    auto merge_types = [&](const Block& a, const Block& b,
                           std::vector<std::pair<int16_t, int16_t>>& out) -> bool {
        out.clear();
        size_t i = 0, j = 0;
        while (i < a.types.size() && j < b.types.size()) {
            if (a.types[i].first < b.types[j].first) out.push_back(a.types[i++]);
            else if (b.types[j].first < a.types[i].first) out.push_back(b.types[j++]);
            else {
                int tid = a.types[i].first;
                int sum = a.types[i].second + b.types[j].second;
                if (sum > avail[tid]) return false;
                out.push_back({int16_t(tid), int16_t(sum)});
                ++i; ++j;
            }
        }
        while (i < a.types.size()) out.push_back(a.types[i++]);
        while (j < b.types.size()) out.push_back(b.types[j++]);
        return true;
    };

    // 3. Multi-level Exact-Height Flush X/Y + Optional Near-Height X/Y + Sound Ceiling-Targeted Z-Stack GPB
    std::vector<int> prev_level(blocks.size());
    std::iota(prev_level.begin(), prev_level.end(), 0);
    std::vector<std::pair<int16_t, int16_t>> merged_types;
    merged_types.reserve(16);

    for (int lvl = 1; lvl <= max_levels && static_cast<int>(blocks.size()) < max_blocks; ++lvl) {
        int rem_budget = max_blocks - static_cast<int>(blocks.size());
        int level_cap = std::min(rem_budget, std::max(800, max_blocks / std::max(1, max_levels)));
        std::vector<Block> cand_level;
        cand_level.reserve(size_t(level_cap) * 3);

        auto try_merge = [&](const Block& a0, const Block& b0, int ax, bool exact_z_only) -> bool {
            if (a0.box_vol + b0.box_vol > max_bvol) return false;
            if (a0.n_boxes + b0.n_boxes > 160) return false;

            const Block* pa = &a0;
            const Block* pb = &b0;
            if (ax < 2 && pb->dz > pa->dz) std::swap(pa, pb);
            const Block& a = *pa;
            const Block& b = *pb;

            int ndx = 0, ndy = 0, ndz = 0, nax = 0, nay = 0;
            bool swap_z = false;

            if (ax == 0) {
                if (exact_z_only && a.dz != b.dz) return false;
                ndx = a.dx + b.dx;
                ndy = std::max(a.dy, b.dy);
                ndz = a.dz;
                if (a.dz == b.dz && a.ax == a.dx && b.ax == b.dx) {
                    nax = ndx;
                    nay = std::min(a.ay, b.ay);
                } else if (!exact_z_only) {
                    // Sound non-flush X-join: taller block a sits at (0,0,0), top is [0..a.ax] x [0..a.ay]
                    nax = a.ax;
                    nay = a.ay;
                    if (double(int64_t(nax) * nay) / double(int64_t(ndx) * ndy) < min_area_fill &&
                        near_target_h(ndz) > 8) return false;
                } else {
                    return false;
                }
            } else if (ax == 1) {
                if (exact_z_only && a.dz != b.dz) return false;
                ndx = std::max(a.dx, b.dx);
                ndy = a.dy + b.dy;
                ndz = a.dz;
                if (a.dz == b.dz && a.ay == a.dy && b.ay == b.dy) {
                    nax = std::min(a.ax, b.ax);
                    nay = ndy;
                } else if (!exact_z_only) {
                    nax = a.ax;
                    nay = a.ay;
                    if (double(int64_t(nax) * nay) / double(int64_t(ndx) * ndy) < min_area_fill &&
                        near_target_h(ndz) > 8) return false;
                } else {
                    return false;
                }
            } else {
                bool b_on_a = (b.dx <= a.ax && b.dy <= a.ay);
                bool a_on_b = (a.dx <= b.ax && a.dy <= b.ay);
                if (!b_on_a && !a_on_b) return false;
                if (b_on_a && a_on_b) {
                    swap_z = (int64_t(b.dx) * b.dy > int64_t(a.dx) * a.dy);
                } else {
                    swap_z = !b_on_a;
                }
                const Block& bot = swap_z ? b : a;
                const Block& top = swap_z ? a : b;
                ndx = bot.dx;
                ndy = bot.dy;
                ndz = bot.dz + top.dz;
                nax = top.ax;
                nay = top.ay;
            }

            if (ndx > max_L || ndy > max_W || ndz > max_H) return false;
            if (!fits_any_space(fit_spaces, ndx, ndy, ndz)) return false;
            int64_t bvol = a.box_vol + b.box_vol;
            int64_t bbv = int64_t(ndx) * ndy * ndz;
            double fill = double(bvol) / double(bbv);
            if (fill < min_fill) return false;

            if (!merge_types(a, b, merged_types)) return false;
            uint64_t dh = compute_demand_hash(merged_types);
            BlockKey key{int16_t(ndx), int16_t(ndy), int16_t(ndz),
                         int16_t(nax), int16_t(nay), dh};
            if (seen.find(key) != seen.end()) return false;

            const Block& first = (ax == 2 && swap_z) ? b : a;
            const Block& second = (ax == 2 && swap_z) ? a : b;

            Block c;
            c.dx = ndx; c.dy = ndy; c.dz = ndz;
            c.ax = nax; c.ay = nay;
            c.box_vol = bvol; c.bb_vol = bbv; c.fill = fill;
            c.n_boxes = first.n_boxes + second.n_boxes;
            c.is_single = false; c.demand_hash = dh;
            c.types = merged_types;
            c.boxes.reserve(first.boxes.size() + second.boxes.size());
            c.boxes = first.boxes;
            int16_t ox = (ax == 0) ? int16_t(first.dx) : 0;
            int16_t oy = (ax == 1) ? int16_t(first.dy) : 0;
            int16_t oz = (ax == 2) ? int16_t(first.dz) : 0;
            for (const auto& sb : second.boxes) {
                c.boxes.push_back({sb.type_idx, int16_t(sb.x + ox), int16_t(sb.y + oy),
                                   int16_t(sb.z + oz), sb.dx, sb.dy, sb.dz});
            }
            seen.insert(key);
            cand_level.push_back(std::move(c));
            return true;
        };

        std::vector<std::vector<int>> by_dz(max_H + 1);
        for (int i = 0; i < static_cast<int>(blocks.size()); ++i) {
            if (blocks[i].dz <= max_H) by_dz[blocks[i].dz].push_back(i);
        }

        std::vector<int> queries = prev_level;
        const size_t max_q = fit_spaces ? 650 : 1800;
        if (queries.size() > max_q) {
            std::sort(queries.begin(), queries.end(), [&](int i, int j) {
                return blocks[i].box_vol < blocks[j].box_vol;
            });
            std::vector<int> picked;
            picked.reserve(max_q);
            double step = double(queries.size()) / double(max_q);
            for (size_t i = 0; i < max_q; ++i)
                picked.push_back(queries[std::min(queries.size() - 1, size_t(i * step))]);
            queries = std::move(picked);
        }

        const double fill_tol = std::max(0.04, (1.0 - min_fill) * 3.0);
        const int cand_limit = level_cap * 3;

        // (A) Exact-height flush X-joins and Y-joins
        for (int ida : queries) {
            if (static_cast<int>(cand_level.size()) >= cand_limit) break;
            const Block& a = blocks[ida];
            if (a.box_vol * 2 > max_bvol) continue;
            const auto& bucket = by_dz[a.dz];
            if (bucket.empty()) continue;

            if (a.ax == a.dx) {
                int added = 0;
                for (int idb : bucket) {
                    if (lvl == 1 && idb < ida) continue;
                    const Block& b = blocks[idb];
                    if (b.ax != b.dx || a.dx + b.dx > max_L) continue;
                    int max_y = std::max(a.dy, b.dy), min_y = std::min(a.dy, b.dy);
                    if (double(min_y) < double(max_y) * (1.0 - fill_tol)) continue;
                    if (try_merge(a, b, 0, true)) {
                        if (++added >= 50 || static_cast<int>(cand_level.size()) >= cand_limit) break;
                    }
                }
            }
            if (a.ay == a.dy && static_cast<int>(cand_level.size()) < cand_limit) {
                int added = 0;
                for (int idb : bucket) {
                    if (lvl == 1 && idb < ida) continue;
                    const Block& b = blocks[idb];
                    if (b.ay != b.dy || a.dy + b.dy > max_W) continue;
                    int max_x = std::max(a.dx, b.dx), min_x = std::min(a.dx, b.dx);
                    if (double(min_x) < double(max_x) * (1.0 - fill_tol)) continue;
                    if (try_merge(a, b, 1, true)) {
                        if (++added >= 50 || static_cast<int>(cand_level.size()) >= cand_limit) break;
                    }
                }
            }
        }

        // (A2) Optional near-height X/Y joins (for low-K / Wave-3 / LNS repair richness)
        if (allow_near_height_xy && static_cast<int>(cand_level.size()) < (cand_limit * 2) / 3) {
            int max_dz_diff_base = std::max(2, int(max_H * std::max(0.025, (1.0 - min_fill) * 1.6)));
            for (int ida : queries) {
                if (static_cast<int>(cand_level.size()) >= (cand_limit * 3) / 4) break;
                const Block& a = blocks[ida];
                if (a.box_vol * 2 > max_bvol) continue;
                int dz_tol = std::max(1, std::min(max_dz_diff_base, int(a.dz * std::max(0.03, (1.0 - min_fill) * 2.0))));
                int z_lo = std::max(1, a.dz - dz_tol);
                int z_hi = std::min(max_H, a.dz + dz_tol);
                int added = 0;
                for (int z = z_lo; z <= z_hi && added < 16; ++z) {
                    if (z == a.dz) continue;
                    for (int idb : by_dz[z]) {
                        if (lvl == 1 && idb < ida) continue;
                        const Block& b = blocks[idb];
                        if (a.dx + b.dx <= max_L) {
                            int max_y = std::max(a.dy, b.dy), min_y = std::min(a.dy, b.dy);
                            if (double(min_y) >= double(max_y) * (1.0 - fill_tol)) {
                                if (try_merge(a, b, 0, false)) {
                                    if (++added >= 16 || static_cast<int>(cand_level.size()) >= (cand_limit * 3) / 4) break;
                                }
                            }
                        }
                        if (a.dy + b.dy <= max_W && added < 16) {
                            int max_x = std::max(a.dx, b.dx), min_x = std::min(a.dx, b.dx);
                            if (double(min_x) >= double(max_x) * (1.0 - fill_tol)) {
                                if (try_merge(a, b, 1, false)) {
                                    if (++added >= 16 || static_cast<int>(cand_level.size()) >= (cand_limit * 3) / 4) break;
                                }
                            }
                        }
                    }
                }
            }
        }

        // (B) Wide Sound Z-stacking + Target-Height Ceiling-Closing Top Caps
        if (static_cast<int>(cand_level.size()) < cand_limit) {
            std::vector<int> by_dx(blocks.size());
            std::iota(by_dx.begin(), by_dx.end(), 0);
            std::sort(by_dx.begin(), by_dx.end(), [&](int i, int j) {
                if (blocks[i].dx != blocks[j].dx) return blocks[i].dx < blocks[j].dx;
                return blocks[i].dy < blocks[j].dy;
            });

            const double z_tol_wide = std::max(0.18, (1.0 - min_fill) * 9.0);
            for (int ida : queries) {
                if (static_cast<int>(cand_level.size()) >= cand_limit) break;
                const Block& a = blocks[ida];
                if (a.box_vol * 2 > max_bvol) continue;

                // Prioritize ceiling-closing / cavity-height-closing top caps
                int ceil_added = 0;
                for (int th : target_hs) {
                    if (a.dz >= th || ceil_added >= 16) continue;
                    int lo_z_need = std::max(1, th - a.dz - 6);
                    int hi_z_need = th - a.dz;
                    for (int tz = hi_z_need; tz >= lo_z_need && ceil_added < 16; --tz) {
                        if (tz < 1 || tz > max_H) continue;
                        for (int idb : by_dz[tz]) {
                            const Block& b = blocks[idb];
                            if (b.dx > a.ax || b.dy > a.ay) continue;
                            if (try_merge(a, b, 2, true)) {
                                if (++ceil_added >= 16 || static_cast<int>(cand_level.size()) >= cand_limit) break;
                            }
                        }
                    }
                    if (static_cast<int>(cand_level.size()) >= cand_limit) break;
                }
                if (static_cast<int>(cand_level.size()) >= cand_limit) break;

                // General sound Z-stacking over wide algebraic footprint window
                int lo_x = int(a.ax * (1.0 - z_tol_wide));
                int hi_x = a.ax;
                auto it = std::lower_bound(by_dx.begin(), by_dx.end(), lo_x,
                                           [&](int id, int val) { return blocks[id].dx < val; });
                int added = 0, scanned = 0;
                for (; it != by_dx.end() && blocks[*it].dx <= hi_x; ++it) {
                    int idb = *it;
                    const Block& b = blocks[idb];
                    if (b.dy > a.ay || b.dy < int(a.ay * (1.0 - z_tol_wide))) continue;
                    if (a.dz + b.dz > max_H) continue;
                    if (try_merge(a, b, 2, true)) {
                        if (++added >= 45 || static_cast<int>(cand_level.size()) >= cand_limit) break;
                    }
                    if (++scanned >= 300) break;
                }
            }
        }

        if (cand_level.empty()) break;

        if (static_cast<int>(cand_level.size()) > level_cap) {
            auto priority_key = [&](const Block& b) -> double {
                int gap = near_target_h(b.dz);
                double ceil_boost = (gap <= 4) ? 0.030 : ((gap <= 8) ? 0.015 : 0.0);
                return b.fill + ceil_boost;
            };
            std::sort(cand_level.begin(), cand_level.end(), [&](const Block& a, const Block& b) {
                double pa = priority_key(a), pb = priority_key(b);
                if (std::abs(pa - pb) > 0.002) return pa > pb;
                return a.box_vol > b.box_vol;
            });
            int keep_top = level_cap / 2;
            std::vector<Block> kept;
            kept.reserve(level_cap);
            for (int i = 0; i < keep_top; ++i) kept.push_back(std::move(cand_level[i]));
            std::vector<Block> rem_v;
            rem_v.reserve(cand_level.size() - keep_top);
            for (size_t i = keep_top; i < cand_level.size(); ++i) rem_v.push_back(std::move(cand_level[i]));
            std::sort(rem_v.begin(), rem_v.end(), [](const Block& a, const Block& b) {
                return a.box_vol < b.box_vol;
            });
            int need = level_cap - keep_top;
            double step = double(rem_v.size()) / double(need);
            for (int i = 0; i < need; ++i)
                kept.push_back(std::move(rem_v[std::min(rem_v.size() - 1, size_t(i * step))]));
            cand_level = std::move(kept);
        }

        prev_level.clear();
        for (auto& nb : cand_level) {
            prev_level.push_back(static_cast<int>(blocks.size()));
            blocks.push_back(std::move(nb));
        }
    }

    if (blocks.size() > n_single) {
        std::sort(blocks.begin() + n_single, blocks.end(), [](const Block& a, const Block& b) {
            if (a.box_vol != b.box_vol) return a.box_vol > b.box_vol;
            return a.fill > b.fill;
        });
    }

    BlockLibrary lib;
    lib.meta.reserve(blocks.size());
    lib.boxes.reserve(blocks.size());
    for (size_t i = 0; i < blocks.size(); ++i) {
        const auto& b = blocks[i];
        BlockMeta m{};
        m.dx = int16_t(b.dx); m.dy = int16_t(b.dy); m.dz = int16_t(b.dz);
        m.ax = int16_t(b.ax); m.ay = int16_t(b.ay);
        m.n_types = static_cast<uint16_t>(b.types.size());
        m.n_boxes = static_cast<uint16_t>(std::min(65535, b.n_boxes));
        m.type_offset = static_cast<uint32_t>(lib.type_ids.size());
        m.box_vol = b.box_vol;
        m.bb_vol = b.bb_vol;
        m.fill = static_cast<float>(b.fill);
        m.nbox_pow = static_cast<float>(std::pow(1.0 / double(std::max(1, b.n_boxes)), 0.20));
        m.top_ratio = static_cast<float>(double(int64_t(b.ax) * b.ay) /
                                         double(std::max<int64_t>(1, int64_t(b.dx) * b.dy)));
        m.dual_vol = static_cast<float>(b.box_vol);
        for (const auto& [tid, cnt] : b.types) {
            lib.type_ids.push_back(tid);
            lib.type_cnts.push_back(cnt);
        }
        lib.meta.push_back(m);
        lib.boxes.push_back(std::move(blocks[i].boxes));
    }
    return lib;
}

// ============================================================================
// Unified Ceiling-Closure + Deck-Aware Near-Contact Structural Evaluator
// ============================================================================

struct EvalParams {
    double alpha_cs = 3.5;      // strong proximity contact exponent
    double beta_loss = 1.0;     // normalized packable volume loss exponent
    double gamma_nbox = 0.20;   // small-box preservation exponent (1/n_boxes)^gamma
    double p_near = 0.04;       // near-contact tolerance (4% of block dim)
    double flush_bonus = 0.22;  // coplanar flush-top deck bridging bonus
    double dead_pen = 0.25;     // dead ceiling air / unviable top penalty
    double ceil_gap_pen = 0.10; // mild top-half unfillable ceiling-gap penalty
    double deck_bonus = 0.10;   // usable flat top-deck packable area bonus
    double scarcity_w = 0.18;   // last-space scarcity urgency weight (fit_cnt == 1)
    double noise = 0.0;         // optional diversification noise for LNS repairs
    int space_rule = 0;         // 0: Manhattan corner, 1: floor-up, 2: Araya 4-corner, 3: min_dim, 4: cavity-first
    bool exact_post_vloss = true;
    bool try_best_corner = false;
    bool use_deck_shaping = true;
    bool use_dual = false;
};

struct SpaceAnchor {
    int key0, key1, key2;
    int64_t tie_vol; // smaller is preferred
    int corner_id;
};

inline SpaceAnchor compute_space_anchor(const Instance& inst, const Space& sp, int space_rule) {
    int cx = (sp.x1 <= inst.L - sp.x2) ? 0 : 1;
    int cy = (sp.y1 <= inst.W - sp.y2) ? 0 : 1;
    int dx_d = cx ? (inst.L - sp.x2) : sp.x1;
    int dy_d = cy ? (inst.W - sp.y2) : sp.y1;
    int dz_d = sp.z1;
    int cid = cx | (cy << 1);
    int mdist = dx_d + dy_d + dz_d;

    if (space_rule == 0) {
        return {mdist, dz_d, 0, -sp.vol(), cid};
    } else if (space_rule == 1) {
        return {dz_d, mdist, 0, -sp.vol(), cid};
    } else if (space_rule == 2) {
        // Araya 4-corner sorted-distance tuple
        int bd0 = 1000000, bd1 = 1000000, bd2 = 1000000, bc = 0;
        for (int c = 0; c < 4; ++c) {
            int px = (c & 1) ? sp.x2 : sp.x1;
            int py = (c & 2) ? sp.y2 : sp.y1;
            int a = std::min(px, inst.L - px);
            int b = std::min(py, inst.W - py);
            int d = sp.z1;
            if (a > b) std::swap(a, b);
            if (b > d) std::swap(b, d);
            if (a > b) std::swap(a, b);
            if (std::tie(a, b, d) < std::tie(bd0, bd1, bd2)) {
                bd0 = a; bd1 = b; bd2 = d; bc = c;
            }
        }
        return {bd0, bd1, bd2, int64_t(sp.min_dim()), bc};
    } else if (space_rule == 3) {
        return {sp.min_dim(), mdist, dz_d, sp.vol(), cid};
    } else {
        // space_rule == 4: Cavity-first (lowest z1, tightest min_dim, smallest volume)
        return {dz_d, sp.min_dim(), mdist, sp.vol(), cid};
    }
}

inline void corner_to_origin_fs(const Space& sp, int corner_id, int dx, int dy,
                                int& ox, int& oy, int& oz) {
    ox = (corner_id & 1) ? (sp.x2 - dx) : sp.x1;
    oy = (corner_id & 2) ? (sp.y2 - dy) : sp.y1;
    oz = sp.z1;
}

inline double compute_cs_and_flush(const Instance& inst, const std::vector<PlacedCuboid>& placed,
                                   int ox, int oy, int oz, int dx, int dy, int dz,
                                   int ax, int ay, double p_near,
                                   double& out_flush_ratio) {
    const int x2 = ox + dx, y2 = oy + dy, z2 = oz + dz;
    const int tx2 = ox + ax, ty2 = oy + ay;
    const int64_t a_yz = int64_t(dy) * dz;
    const int64_t a_xz = int64_t(dx) * dz;
    const int64_t a_xy = int64_t(dx) * dy;
    const int64_t total_area = 2 * (a_yz + a_xz + a_xy);
    if (total_area <= 0) { out_flush_ratio = 0.0; return 0.0; }

    const int px = static_cast<int>(p_near * dx);
    const int py = static_cast<int>(p_near * dy);
    const int pz = static_cast<int>(p_near * dz);

    int64_t contact = 0;
    int64_t flush_edge = 0;

    if (ox <= px) contact += a_yz;
    if (x2 >= inst.L - px) contact += a_yz;
    if (oy <= py) contact += a_xz;
    if (y2 >= inst.W - py) contact += a_xz;
    if (oz <= pz) contact += a_xy;
    if (z2 >= inst.H - pz) contact += a_xy;

    const int ex1 = ox - px, ex2 = x2 + px;
    const int ey1 = oy - py, ey2 = y2 + py;
    const int ez1 = oz - pz, ez2 = z2 + pz;

    for (const auto& q : placed) {
        if (q.x2 < ex1 || q.x1 > ex2 || q.y2 < ey1 || q.y1 > ey2 || q.z2 < ez1 || q.z1 > ez2)
            continue;

        int oy1 = std::max(oy, int(q.y1)), oy2 = std::min(y2, int(q.y2));
        int oz1 = std::max(oz, int(q.z1)), oz2 = std::min(z2, int(q.z2));
        if (oy1 < oy2 && oz1 < oz2) {
            if (q.x2 >= ex1 && q.x2 <= ox) {
                contact += int64_t(oy2 - oy1) * (oz2 - oz1);
                if (q.z2 == z2 && q.x1 + q.ax == ox && ax > 0) {
                    int fy1 = std::max(oy, int(q.y1)), fy2 = std::min(ty2, int(q.y1 + q.ay));
                    if (fy1 < fy2) flush_edge += (fy2 - fy1);
                }
            } else if (q.x1 >= x2 && q.x1 <= ex2) {
                contact += int64_t(oy2 - oy1) * (oz2 - oz1);
                if (q.z2 == z2 && q.x1 == tx2 && ax == dx) {
                    int fy1 = std::max(oy, int(q.y1)), fy2 = std::min(ty2, int(q.y1 + q.ay));
                    if (fy1 < fy2) flush_edge += (fy2 - fy1);
                }
            }
            continue;
        }

        int ox1 = std::max(ox, int(q.x1)), ox2 = std::min(x2, int(q.x2));
        if (ox1 < ox2 && oz1 < oz2) {
            if (q.y2 >= ey1 && q.y2 <= oy) {
                contact += int64_t(ox2 - ox1) * (oz2 - oz1);
                if (q.z2 == z2 && q.y1 + q.ay == oy && ay > 0) {
                    int fx1 = std::max(ox, int(q.x1)), fx2 = std::min(tx2, int(q.x1 + q.ax));
                    if (fx1 < fx2) flush_edge += (fx2 - fx1);
                }
            } else if (q.y1 >= y2 && q.y1 <= ey2) {
                contact += int64_t(ox2 - ox1) * (oz2 - oz1);
                if (q.z2 == z2 && q.y1 == ty2 && ay == dy) {
                    int fx1 = std::max(ox, int(q.x1)), fx2 = std::min(tx2, int(q.x1 + q.ax));
                    if (fx1 < fx2) flush_edge += (fx2 - fx1);
                }
            }
            continue;
        }

        if (ox1 < ox2 && oy1 < oy2) {
            if ((q.z2 >= ez1 && q.z2 <= oz) || (q.z1 >= z2 && q.z1 <= ez2)) {
                contact += int64_t(ox2 - ox1) * (oy2 - oy1);
            }
        }
    }

    if (contact > total_area) contact = total_area;
    int64_t perim = 2 * int64_t(dx + dy);
    out_flush_ratio = (perim > 0) ? std::min(1.0, double(flush_edge) / double(perim)) : 0.0;
    return std::max(0.05, double(contact) / double(total_area));
}

inline double fast_space_cs_proxy(const Instance& inst, const Space& sp, const BlockMeta& bm, double p_near) {
    int64_t a_yz = int64_t(bm.dy) * bm.dz;
    int64_t a_xz = int64_t(bm.dx) * bm.dz;
    int64_t a_xy = int64_t(bm.dx) * bm.dy;
    int64_t tot = 2 * (a_yz + a_xz + a_xy);
    if (tot <= 0) return 0.5;
    int64_t c = a_yz + a_xz + a_xy;
    if (sp.dx() - bm.dx <= int(p_near * bm.dx)) c += a_yz;
    if (sp.dy() - bm.dy <= int(p_near * bm.dy)) c += a_xz;
    if (sp.dz() - bm.dz <= int(p_near * bm.dz) || (inst.H - (int(sp.z1) + int(bm.dz)) <= int(p_near * bm.dz)))
        c += a_xy;
    return std::max(0.15, double(c) / double(tot));
}

inline double eval_structural_core(const Instance& inst, const Space& sp, const BlockMeta& bm,
                                   int fx, int fy, int fz, int fz_ceil,
                                   const AxisKnapsack& ak, int64_t packable_sp_vol,
                                   int mdx, int mdy, int mdz,
                                   const EvalParams& ep, double cs, double flush_ratio,
                                   double urgency_mult) {
    const int64_t eff_vol = int64_t(bm.dx + fx) * int64_t(bm.dy + fy) * int64_t(bm.dz + fz);
    double keep_ratio = std::min(1.0, double(eff_vol) / double(packable_sp_vol));
    if (keep_ratio < 0.01) keep_ratio = 0.01;

    double vol_term = ep.use_dual ? double(bm.dual_vol) : double(bm.box_vol);
    double fill_term = double(bm.fill) * double(bm.fill);
    double nbox_term = (ep.gamma_nbox > 0.0) ? double(bm.nbox_pow) : 1.0;

    double cs_term;
    if (ep.alpha_cs == 4.0) {
        double c2 = cs * cs;
        cs_term = c2 * c2;
    } else if (ep.alpha_cs == 3.5) {
        double c2 = cs * cs;
        cs_term = c2 * cs * std::sqrt(cs);
    } else if (ep.alpha_cs == 3.0) {
        cs_term = cs * cs * cs;
    } else {
        cs_term = std::pow(cs, ep.alpha_cs);
    }
    double loss_term = (ep.beta_loss == 1.0) ? keep_ratio : std::pow(keep_ratio, ep.beta_loss);

    double deck_mult = 1.0;
    if (ep.use_deck_shaping) {
        if (flush_ratio > 0.0 && ep.flush_bonus > 0.0) {
            deck_mult *= (1.0 + ep.flush_bonus * flush_ratio);
        }

        int z2 = int(sp.z1) + int(bm.dz);
        int rem_h = inst.H - z2;
        int ceil_gap = std::max(0, rem_h - fz_ceil);

        if (rem_h == 0) {
            deck_mult *= 1.05;
        } else if (rem_h < mdz) {
            double dead_frac = double(rem_h) / double(std::max(1, sp.dz()));
            deck_mult *= std::max(0.55, 1.0 - ep.dead_pen * dead_frac);
        } else {
            if (ceil_gap == 0) {
                deck_mult *= 1.02;
            } else if (ep.ceil_gap_pen > 0.0 && z2 * 2 >= inst.H) {
                double gfrac = double(ceil_gap) / double(std::max(1, sp.dz()));
                deck_mult *= std::max(0.75, 1.0 - ep.ceil_gap_pen * gfrac);
            }
            if (flush_ratio <= 0.0 && (bm.ax < mdx || bm.ay < mdy)) {
                double dead_frac = double(rem_h) / double(std::max(1, sp.dz()));
                deck_mult *= std::max(0.50, 1.0 - 1.15 * ep.dead_pen * dead_frac);
            } else {
                double overhang = 1.0 - double(bm.top_ratio);
                if (overhang > 0.0) {
                    double h_frac = double(rem_h) / double(inst.H);
                    deck_mult *= std::max(0.70, 1.0 - ep.dead_pen * overhang * h_frac);
                }
                if (ep.deck_bonus > 0.0) {
                    int fax = ak.bx.max_fit(bm.ax);
                    int fay = ak.by.max_fit(bm.ay);
                    double deck_util = double(int64_t(fax) * fay) /
                                       double(std::max<int64_t>(1, int64_t(bm.dx) * bm.dy));
                    deck_mult *= (1.0 + ep.deck_bonus * deck_util);
                }
            }
        }
    }

    return vol_term * loss_term * cs_term * nbox_term * fill_term * deck_mult * urgency_mult;
}

struct CandMove {
    double score;
    int block_idx;
    int ox, oy, oz;
};

void compute_last_space_flags(const Instance& inst, const std::vector<Space>& spaces,
                              const std::vector<int>& rem, int chosen_idx,
                              std::vector<uint8_t>& out_urgent) {
    const int K = static_cast<int>(inst.items.size());
    out_urgent.assign(K, 0);
    if (spaces.size() <= 1) return;

    const Space& csp = spaces[chosen_idx];
    for (int t = 0; t < K; ++t) {
        if (rem[t] <= 0) continue;
        bool fits_chosen = false;
        for (const auto& o : inst.items[t].orientations) {
            if (o[0] <= csp.dx() && o[1] <= csp.dy() && o[2] <= csp.dz()) {
                fits_chosen = true;
                break;
            }
        }
        if (!fits_chosen) continue;

        bool fits_other = false;
        for (int si = 0; si < static_cast<int>(spaces.size()); ++si) {
            if (si == chosen_idx) continue;
            const Space& sp = spaces[si];
            for (const auto& o : inst.items[t].orientations) {
                if (o[0] <= sp.dx() && o[1] <= sp.dy() && o[2] <= sp.dz()) {
                    fits_other = true;
                    break;
                }
            }
            if (fits_other) break;
        }
        if (!fits_other) out_urgent[t] = 1;
    }
}

int select_space_and_candidates(const Instance& inst, const BlockLibrary& lib,
                                std::vector<Space>& spaces,
                                const std::vector<PlacedCuboid>& placed,
                                const std::vector<int>& rem,
                                const std::vector<int>* active_blocks,
                                const EvalParams& ep, int top_k,
                                const AxisKnapsack& ak, int mdx, int mdy, int mdz,
                                bool is_beam_expand,
                                std::vector<CandMove>& out_cands,
                                uint64_t rng_seed = 0) {
    out_cands.clear();
    if (spaces.empty()) return -1;

    const int nsp = static_cast<int>(spaces.size());
    static std::vector<std::pair<SpaceAnchor, int>> order;
    order.resize(nsp);
    for (int i = 0; i < nsp; ++i) {
        order[i] = {compute_space_anchor(inst, spaces[i], ep.space_rule), i};
    }

    std::sort(order.begin(), order.end(), [&](const auto& a, const auto& b) {
        if (a.first.key0 != b.first.key0) return a.first.key0 < b.first.key0;
        if (a.first.key1 != b.first.key1) return a.first.key1 < b.first.key1;
        if (a.first.key2 != b.first.key2) return a.first.key2 < b.first.key2;
        if (a.first.tie_vol != b.first.tie_vol) return a.first.tie_vol < b.first.tie_vol;
        const Space& sa = spaces[a.second];
        const Space& sb = spaces[b.second];
        if (sa.x1 != sb.x1) return sa.x1 < sb.x1;
        if (sa.y1 != sb.y1) return sa.y1 < sb.y1;
        return sa.z1 < sb.z1;
    });

    static std::vector<uint8_t> dead;
    dead.assign(nsp, 0);
    int chosen_idx = -1;
    const int pre_k = is_beam_expand ? std::max(64, top_k * 2 + 24) : 34;

    static std::vector<std::pair<double, int>> prelim;
    static std::vector<uint8_t> urgent_types;

    for (const auto& [anc, sidx] : order) {
        const Space& sp = spaces[sidx];
        const int sdx = sp.dx(), sdy = sp.dy(), sdz = sp.dz();
        prelim.clear();

        int mL = ak.bx.max_fit(sdx);
        int mW = ak.by.max_fit(sdy);
        int mH = ak.bz.max_fit(sdz);
        int64_t packable_sp_vol = std::max<int64_t>(1, int64_t(mL) * mW * mH);

        auto score_stage1 = [&](const BlockMeta& bm) -> double {
            int fx = ak.bx.max_fit(sdx - bm.dx);
            int fy = ak.by.max_fit(sdy - bm.dy);
            int fz = ak.bz.max_fit(sdz - bm.dz);
            int rem_h = inst.H - (int(sp.z1) + int(bm.dz));
            int fz_c = (rem_h == sdz - bm.dz) ? fz : ak.bz.max_fit(rem_h);
            double pcs = fast_space_cs_proxy(inst, sp, bm, ep.p_near);
            return eval_structural_core(inst, sp, bm, fx, fy, fz, fz_c, ak, packable_sp_vol,
                                        mdx, mdy, mdz, ep, pcs, 0.0, 1.0);
        };

        if (active_blocks) {
            for (int bi : *active_blocks) {
                const BlockMeta& bm = lib.meta[bi];
                if (bm.dx > sdx || bm.dy > sdy || bm.dz > sdz) continue;
                prelim.emplace_back(score_stage1(bm), bi);
            }
        } else {
            const int nb = static_cast<int>(lib.meta.size());
            for (int bi = 0; bi < nb; ++bi) {
                const BlockMeta& bm = lib.meta[bi];
                if (bm.dx > sdx || bm.dy > sdy || bm.dz > sdz) continue;
                if (!block_available(lib, bi, rem)) continue;
                prelim.emplace_back(score_stage1(bm), bi);
            }
        }

        if (prelim.empty()) {
            dead[sidx] = 1;
            continue;
        }

        chosen_idx = sidx;
        if (static_cast<int>(prelim.size()) > pre_k) {
            std::nth_element(prelim.begin(), prelim.begin() + pre_k, prelim.end(),
                             [](const auto& a, const auto& b) { return a.first > b.first; });
            prelim.resize(pre_k);
        }

        bool use_urg = is_beam_expand && ep.scarcity_w > 0.0 && spaces.size() > 1;
        if (use_urg) compute_last_space_flags(inst, spaces, rem, sidx, urgent_types);

        for (const auto& [pre_sc, bi] : prelim) {
            (void)pre_sc;
            const BlockMeta& bm = lib.meta[bi];

            double urg_mult = 1.0;
            if (use_urg) {
                int64_t uvol = 0;
                uint32_t off = bm.type_offset;
                for (uint16_t k = 0; k < bm.n_types; ++k) {
                    int tid = lib.type_ids[off + k];
                    if (urgent_types[tid]) uvol += int64_t(lib.type_cnts[off + k]) * inst.items[tid].vol;
                }
                if (uvol > 0) {
                    urg_mult = 1.0 + ep.scarcity_w * (double(uvol) / double(std::max<int64_t>(1, bm.box_vol)));
                }
            }

            int ox = 0, oy = 0, oz = 0;
            double cs = 0.0, flush_r = 0.0;
            if (!ep.try_best_corner || !is_beam_expand) {
                corner_to_origin_fs(sp, anc.corner_id, bm.dx, bm.dy, ox, oy, oz);
                cs = compute_cs_and_flush(inst, placed, ox, oy, oz, bm.dx, bm.dy, bm.dz,
                                          bm.ax, bm.ay, ep.p_near, flush_r);
            } else {
                double best_c = -1.0;
                for (int c = 0; c < 4; ++c) {
                    int tx, ty, tz;
                    corner_to_origin_fs(sp, c, bm.dx, bm.dy, tx, ty, tz);
                    double tfl = 0.0;
                    double tcs = compute_cs_and_flush(inst, placed, tx, ty, tz, bm.dx, bm.dy, bm.dz,
                                                      bm.ax, bm.ay, ep.p_near, tfl);
                    double comb = tcs + 0.15 * tfl + ((c == anc.corner_id) ? 0.01 : 0.0);
                    if (comb > best_c) { best_c = comb; cs = tcs; flush_r = tfl; ox = tx; oy = ty; oz = tz; }
                }
            }

            int rx = sdx - bm.dx, ry = sdy - bm.dy, rz = sdz - bm.dz;
            int rem_h = inst.H - (int(sp.z1) + int(bm.dz));
            int fx = ak.bx.max_fit(rx);
            int fy = ak.by.max_fit(ry);
            int fz = ak.bz.max_fit(rz);
            int fz_c = (rem_h == rz) ? fz : ak.bz.max_fit(rem_h);

            if (ep.exact_post_vloss && is_beam_expand) {
                fx = ak.exact_post_fit_axis(inst, lib, bi, rem, 0, rx, fx);
                fy = ak.exact_post_fit_axis(inst, lib, bi, rem, 1, ry, fy);
                fz = ak.exact_post_fit_axis(inst, lib, bi, rem, 2, rz, fz);
                fz_c = (rem_h == rz) ? fz : ak.exact_post_fit_axis(inst, lib, bi, rem, 2, rem_h, fz_c);
            }

            double final_sc = eval_structural_core(inst, sp, bm, fx, fy, fz, fz_c,
                                                   ak, packable_sp_vol, mdx, mdy, mdz,
                                                   ep, cs, flush_r, urg_mult);
            if (ep.noise > 0.0 && rng_seed != 0) {
                uint64_t h = splitmix64(rng_seed ^ (uint64_t(bi) * 0x9e3779b97f4a7c15ULL) ^
                                        uint64_t(ox * 73856093 ^ oy * 19349663 ^ oz * 83492791));
                double u = (double(h & 0xFFFFFFULL) / double(0x1000000ULL)) * 2.0 - 1.0;
                final_sc *= (1.0 + ep.noise * u);
            }
            out_cands.push_back({final_sc, bi, ox, oy, oz});
        }
        break;
    }

    bool any_dead = false;
    for (int i = 0; i < nsp; ++i) if (dead[i]) { any_dead = true; break; }
    if (any_dead) {
        static std::vector<Space> alive;
        alive.clear();
        int new_chosen = -1;
        for (int i = 0; i < nsp; ++i) {
            if (!dead[i]) {
                if (i == chosen_idx) new_chosen = static_cast<int>(alive.size());
                alive.push_back(spaces[i]);
            }
        }
        spaces.assign(alive.begin(), alive.end());
        chosen_idx = new_chosen;
    }

    if (chosen_idx < 0 || out_cands.empty()) return -1;

    if (static_cast<int>(out_cands.size()) > top_k) {
        std::partial_sort(out_cands.begin(), out_cands.begin() + top_k, out_cands.end(),
                          [](const CandMove& a, const CandMove& b) { return a.score > b.score; });
        out_cands.resize(top_k);
    } else {
        std::sort(out_cands.begin(), out_cands.end(),
                  [](const CandMove& a, const CandMove& b) { return a.score > b.score; });
    }
    return chosen_idx;
}

// ============================================================================
// Telemetry & Elite-Path-Guided BSG Engine (Angle A Core)
// ============================================================================

struct DestroyStats {
    const char* name;
    int attempts = 0;
    int accepted = 0;
    int improvements = 0;
    int64_t total_gain_vol = 0;
    double weight = 1.0;
};

struct Telemetry {
    uint64_t rollouts = 0;
    uint64_t bnb_nodes = 0;
    uint64_t bnb_improvements = 0;
    int max_bw = 1;
    int64_t vol_wave0 = 0;
    int64_t vol_phase1 = 0;
    int64_t vol_after_init_bnb = 0;
    int64_t vol_final = 0;
    double phase1_sec = 0.0;
    int dual_waves_run = 0;
    int lns_iters = 0;
    int lns_improvements = 0;
    int plateau_accepts = 0;
    int leaf_polish_gains = 0;
    std::array<DestroyStats, 6> ops = {{
        {"D1_ceil_headspace"},
        {"D2_void_cavity"},
        {"D3_x_slice_shift"},
        {"D4_y_slice_shift"},
        {"D5_z_deck_peel"},
        {"D6_lowdens_tower"},
    }};
};

struct SearchNode {
    std::vector<Space> spaces;
    std::vector<PlacedCuboid> placed;
    std::vector<int> rem;
    std::vector<PlacedBlockStep> steps;
    std::vector<PlacedBlockStep> full_rollout_steps;
    int64_t packed_vol = 0;
    int64_t rollout_vol = 0;
    uint64_t geo_hash = 0;
};

inline uint64_t mix_placement_hash(uint64_t h, int bi, int ox, int oy, int oz) {
    uint64_t x = (uint64_t(uint32_t(bi)) << 36) ^
                 (uint64_t(uint16_t(ox)) << 24) ^
                 (uint64_t(uint16_t(oy)) << 12) ^
                 uint64_t(uint16_t(oz));
    return h ^ splitmix64(x);
}

inline uint64_t node_state_hash(const std::vector<int>& rem, uint64_t geo_hash) {
    uint64_t h = splitmix64(geo_hash);
    for (size_t i = 0; i < rem.size(); ++i) {
        if (rem[i]) h ^= splitmix64((uint64_t(i) << 20) | uint64_t(rem[i]));
    }
    return h;
}

void append_steps_to_boxes(const Instance& inst, const BlockLibrary& lib,
                           const std::vector<PlacedBlockStep>& steps,
                           std::vector<Box>& out) {
    for (const auto& st : steps) {
        for (const auto& sb : lib.boxes[st.block_idx]) {
            out.push_back({int(sb.type_idx), inst.items[sb.type_idx].id,
                           int16_t(st.ox + sb.x), int16_t(st.oy + sb.y), int16_t(st.oz + sb.z),
                           sb.dx, sb.dy, sb.dz});
        }
    }
}

void add_to_elite_pool(std::vector<Solution>& pool, const Solution& cand, size_t max_pool = 6) {
    if (pool.size() >= max_pool && cand.vol <= pool.back().vol) return;
    for (const auto& r : pool) {
        if (r.hash == cand.hash || (r.vol == cand.vol && r.rem == cand.rem)) return;
    }
    pool.push_back(cand);
    std::sort(pool.begin(), pool.end(), [](const Solution& a, const Solution& b) {
        return a.vol > b.vol;
    });
    if (pool.size() > max_pool) pool.resize(max_pool);
}

int64_t greedy_rollout(const Instance& inst, const BlockLibrary& lib,
                       const SearchNode& start, const EvalParams& ep,
                       Telemetry& tel,
                       std::vector<PlacedBlockStep>* out_steps = nullptr,
                       std::vector<int>* out_rem = nullptr,
                       uint64_t rng_seed = 0) {
    ++tel.rollouts;
    std::vector<Space> spaces = start.spaces;
    std::vector<PlacedCuboid> placed = start.placed;
    std::vector<int> rem = start.rem;
    int64_t vol = start.packed_vol;
    if (out_steps) *out_steps = start.steps;

    std::vector<int> active;
    active.reserve(lib.meta.size());
    for (int bi = 0; bi < static_cast<int>(lib.meta.size()); ++bi) {
        if (block_available(lib, bi, rem)) active.push_back(bi);
    }

    AxisKnapsack ak;
    std::vector<CandMove> cands;
    cands.reserve(40);

    int step = 0;
    while (!spaces.empty() && !active.empty()) {
        ak.build(inst, rem);
        int mdx, mdy, mdz;
        min_remaining_dims(inst, rem, mdx, mdy, mdz);
        int sidx = select_space_and_candidates(
            inst, lib, spaces, placed, rem, &active, ep, 1, ak, mdx, mdy, mdz, false, cands,
            rng_seed ? (rng_seed + uint64_t(step) * 1315423911ULL) : 0);
        if (sidx < 0) break;
        const CandMove& mv = cands[0];
        const BlockMeta& bm = lib.meta[mv.block_idx];
        consume_block(lib, mv.block_idx, rem);
        vol += bm.box_vol;
        if (out_steps) out_steps->push_back({mv.block_idx, int16_t(mv.ox), int16_t(mv.oy), int16_t(mv.oz)});

        min_remaining_dims(inst, rem, mdx, mdy, mdz);
        update_spaces_fs(inst, spaces, placed, bm.dx, bm.dy, bm.dz, bm.ax, bm.ay,
                         mv.ox, mv.oy, mv.oz, mdx, mdy, mdz);

        size_t w = 0;
        for (size_t i = 0; i < active.size(); ++i) {
            if (block_available(lib, active[i], rem)) active[w++] = active[i];
        }
        active.resize(w);
        ++step;
    }
    if (out_rem) *out_rem = std::move(rem);
    return vol;
}

void run_bsg_wave(const Instance& inst, const BlockLibrary& lib,
                  const SearchNode& start_node,
                  int beam_width, int branch_factor, const EvalParams& ep,
                  TimePoint deadline, Telemetry& tel,
                  Solution& best_global, std::vector<Solution>* pool = nullptr,
                  const std::vector<Box>* base_kept = nullptr,
                  Solution* local_best = nullptr,
                  uint64_t rng_seed = 0) {
    const int64_t upper_bound = std::min(inst.container_vol, inst.total_item_vol);
    if (best_global.vol >= upper_bound || Clock::now() >= deadline) return;
    if (!base_kept && beam_width > tel.max_bw) tel.max_bw = beam_width;

    auto maybe_record = [&](int64_t total_vol, const std::vector<PlacedBlockStep>& rsteps,
                            const std::vector<int>& rrem) {
        bool need_local = (local_best != nullptr && total_vol > local_best->vol);
        bool need_global = (total_vol > best_global.vol);
        bool need_pool = (pool != nullptr && (pool->size() < 6 || total_vol > pool->back().vol));
        if (!need_local && !need_global && !need_pool) return;

        std::vector<Box> boxes;
        if (base_kept) boxes = *base_kept;
        append_steps_to_boxes(inst, lib, rsteps, boxes);
        int64_t vchk = 0;
        if (!verify_packing_exact(inst, boxes, &vchk) || vchk != total_vol) return;

        Solution cand;
        cand.vol = vchk;
        cand.boxes = std::move(boxes);
        cand.rem = rrem;
        cand.hash = hash_boxes(cand.boxes);

        if (need_pool) add_to_elite_pool(*pool, cand, 6);
        if (need_local) *local_best = cand;
        if (need_global) best_global = std::move(cand);
    };

    SearchNode root = start_node;
    {
        std::vector<PlacedBlockStep> rsteps;
        std::vector<int> rrem;
        int64_t rvol = greedy_rollout(inst, lib, root, ep, tel, &rsteps, &rrem, rng_seed);
        root.rollout_vol = rvol;
        root.full_rollout_steps = rsteps;
        maybe_record(rvol, rsteps, rrem);
        if (beam_width <= 1 || best_global.vol >= upper_bound) return;
    }

    std::vector<SearchNode> beam;
    beam.push_back(std::move(root));

    const int max_level_evals = beam_width * branch_factor;
    int depth = 0;

    while (!beam.empty()) {
        if (Clock::now() >= deadline || best_global.vol >= upper_bound) break;

        int per_node_br = std::max(2, std::min(160,
                                               (max_level_evals + int(beam.size()) - 1) / int(beam.size())));

        std::vector<SearchNode> next_level;
        next_level.reserve(size_t(beam.size()) * (per_node_br + 1));
        std::unordered_set<uint64_t> seen_states;
        seen_states.reserve(size_t(beam.size()) * per_node_br * 2 + 16);

        AxisKnapsack ak;
        std::vector<CandMove> cands;
        cands.reserve(64);
        int child_counter = 0;

        auto expand_child = [&](const SearchNode& parent, int bi, int ox, int oy, int oz,
                                bool is_elite_step) {
            uint64_t ghash = mix_placement_hash(parent.geo_hash, bi, ox, oy, oz);
            std::vector<int> crem = parent.rem;
            consume_block(lib, bi, crem);
            uint64_t shash = node_state_hash(crem, ghash);
            if (!seen_states.insert(shash).second) return;

            const BlockMeta& bm = lib.meta[bi];
            SearchNode child;
            child.rem = std::move(crem);
            child.packed_vol = parent.packed_vol + bm.box_vol;
            child.geo_hash = ghash;
            child.spaces = parent.spaces;
            child.placed = parent.placed;
            int cmdx, cmdy, cmdz;
            min_remaining_dims(inst, child.rem, cmdx, cmdy, cmdz);
            update_spaces_fs(inst, child.spaces, child.placed,
                             bm.dx, bm.dy, bm.dz, bm.ax, bm.ay,
                             ox, oy, oz, cmdx, cmdy, cmdz);
            child.steps = parent.steps;
            child.steps.push_back({bi, int16_t(ox), int16_t(oy), int16_t(oz)});

            if (is_elite_step) {
                child.rollout_vol = parent.rollout_vol;
                child.full_rollout_steps = parent.full_rollout_steps;
            } else {
                std::vector<PlacedBlockStep> rsteps;
                std::vector<int> rrem;
                uint64_t cseed = rng_seed ? (rng_seed + uint64_t(++child_counter) * 2654435761ULL) : 0;
                child.rollout_vol = greedy_rollout(inst, lib, child, ep, tel, &rsteps, &rrem, cseed);
                child.full_rollout_steps = rsteps;
                maybe_record(child.rollout_vol, rsteps, rrem);
            }
            next_level.push_back(std::move(child));
        };

        for (size_t pi = 0; pi < beam.size(); ++pi) {
            if (Clock::now() >= deadline || best_global.vol >= upper_bound) break;
            auto& parent = beam[pi];
            if (parent.spaces.empty()) continue;

            // Elite-path preservation (0 rollout cost!)
            if (parent.full_rollout_steps.size() > parent.steps.size()) {
                const auto& est = parent.full_rollout_steps[parent.steps.size()];
                if (block_available(lib, est.block_idx, parent.rem)) {
                    expand_child(parent, est.block_idx, est.ox, est.oy, est.oz, true);
                }
            }

            ak.build(inst, parent.rem);
            int mdx, mdy, mdz;
            min_remaining_dims(inst, parent.rem, mdx, mdy, mdz);
            uint64_t pseed = rng_seed ? (rng_seed + uint64_t(depth * 1009 + pi) * 0x9e3779b97f4a7c15ULL) : 0;
            int sidx = select_space_and_candidates(inst, lib, parent.spaces, parent.placed,
                                                   parent.rem, nullptr, ep, per_node_br,
                                                   ak, mdx, mdy, mdz, true, cands, pseed);
            if (sidx < 0) continue;

            for (const auto& mv : cands) {
                if (Clock::now() >= deadline || best_global.vol >= upper_bound) break;
                expand_child(parent, mv.block_idx, mv.ox, mv.oy, mv.oz, false);
            }
        }

        if (next_level.empty() || best_global.vol >= upper_bound) break;

        std::sort(next_level.begin(), next_level.end(), [](const SearchNode& a, const SearchNode& b) {
            if (a.rollout_vol != b.rollout_vol) return a.rollout_vol > b.rollout_vol;
            return a.packed_vol > b.packed_vol;
        });

        std::vector<SearchNode> pruned;
        pruned.reserve(beam_width);
        std::vector<uint8_t> taken(next_level.size(), 0);
        std::unordered_set<int64_t> seen_vals;
        seen_vals.reserve(beam_width * 2 + 16);
        for (size_t i = 0; i < next_level.size(); ++i) {
            if (seen_vals.insert(next_level[i].rollout_vol).second) {
                taken[i] = 1;
                pruned.push_back(std::move(next_level[i]));
                if (static_cast<int>(pruned.size()) >= beam_width) break;
            }
        }
        if (static_cast<int>(pruned.size()) < beam_width) {
            for (size_t i = 0; i < next_level.size(); ++i) {
                if (!taken[i]) {
                    pruned.push_back(std::move(next_level[i]));
                    if (static_cast<int>(pruned.size()) >= beam_width) break;
                }
            }
        }
        beam = std::move(pruned);
        ++depth;
    }
}

void run_iterative_widening(const Instance& inst, const BlockLibrary& lib,
                            const SearchNode& root, const EvalParams& ep,
                            int max_bw, int branch_factor,
                            TimePoint deadline, Telemetry& tel,
                            Solution& best_global, std::vector<Solution>* pool = nullptr) {
    const int64_t upper_bound = std::min(inst.container_vol, inst.total_item_vol);
    for (int bw = 1; bw <= max_bw && Clock::now() < deadline && best_global.vol < upper_bound; bw *= 2) {
        int br = std::min(branch_factor, std::max(4, bw));
        run_bsg_wave(inst, lib, root, bw, br, ep, deadline, tel, best_global, pool);
    }
}

// ============================================================================
// Adaptive Dual Shadow-Price Update (Angle A Pillar + Volume-Aware Low-K Fix)
// ============================================================================

void update_dual_shadow_prices(const Instance& inst, const std::vector<Solution>& pool,
                               std::vector<double>& dual_w, double eta) {
    if (pool.empty()) return;
    const int K = static_cast<int>(inst.items.size());
    std::vector<double> stranded_pressure(K, 0.0);

    double w_tot = 0.0;
    size_t m = std::min<size_t>(pool.size(), 4);
    for (size_t i = 0; i < m; ++i) {
        double wi = 1.0 / double(i + 1);
        w_tot += wi;
        double tot_sv = 0.0;
        for (int t = 0; t < K; ++t) {
            if (t < static_cast<int>(pool[i].rem.size()) && pool[i].rem[t] > 0) {
                tot_sv += double(pool[i].rem[t]) * double(inst.items[t].vol);
            }
        }
        for (int t = 0; t < K; ++t) {
            if (inst.items[t].demand > 0 && t < static_cast<int>(pool[i].rem.size())) {
                double cfrac = double(pool[i].rem[t]) / double(inst.items[t].demand);
                if (K <= 10 && tot_sv > 0.0) {
                    // On weakly heterogeneous instances (e.g., BR1), weight stranded giant boxes by volume share!
                    double vfrac = (double(pool[i].rem[t]) * double(inst.items[t].vol)) / tot_sv;
                    stranded_pressure[t] += wi * (0.40 * cfrac + 0.60 * std::min(1.0, vfrac * 2.2));
                } else {
                    stranded_pressure[t] += wi * cfrac;
                }
            }
        }
    }
    if (w_tot <= 0.0) return;
    for (int t = 0; t < K; ++t) stranded_pressure[t] /= w_tot;

    double vw_sum = 0.0, v_sum = 0.0;
    for (int t = 0; t < K; ++t) {
        if (inst.items[t].demand <= 0) continue;
        double delta = (stranded_pressure[t] > 0.0) ? (eta * stranded_pressure[t]) : (-0.12 * eta);
        dual_w[t] = std::clamp(dual_w[t] * std::exp(delta), 0.65, 2.25);
        double tv = double(inst.items[t].vol) * double(inst.items[t].demand);
        vw_sum += dual_w[t] * tv;
        v_sum += tv;
    }
    if (vw_sum > 0.0 && v_sum > 0.0) {
        double norm = v_sum / vw_sum;
        for (int t = 0; t < K; ++t) dual_w[t] = std::clamp(dual_w[t] * norm, 0.65, 2.25);
    }
}

// ============================================================================
// Exact Residual-Cavity DFS Branch-and-Bound (Angle A Pillar)
// ============================================================================

struct ExactBnBSolver {
    const Instance& inst;
    TimePoint deadline;
    uint64_t node_limit;
    uint64_t nodes = 0;
    int64_t best_extra_vol = 0;
    std::vector<Box> best_extra{};
    std::unordered_map<uint64_t, int64_t> tt{};

    ExactBnBSolver(const Instance& in, TimePoint dl, uint64_t lim)
        : inst(in), deadline(dl), node_limit(lim) {}

    struct SingleMove {
        int type_idx;
        int16_t ox, oy, oz;
        int16_t dx, dy, dz;
        int64_t vol;
        int64_t score;
    };

    int64_t compute_upper_bound(const std::vector<Space>& spaces,
                                const std::vector<int>& rem,
                                int64_t free_container_vol) const {
        if (spaces.empty() || free_container_vol <= 0) return 0;

        int64_t sum_sp_vol = 0;
        for (const auto& s : spaces) {
            sum_sp_vol += s.vol();
            if (sum_sp_vol >= free_container_vol) { sum_sp_vol = free_container_vol; break; }
        }

        int64_t fit_item_vol = 0;
        const int K = static_cast<int>(inst.items.size());
        for (int t = 0; t < K; ++t) {
            if (rem[t] <= 0) continue;
            const auto& it = inst.items[t];
            int max_copies = 0;
            for (const auto& s : spaces) {
                int best_in_s = 0;
                for (const auto& o : it.orientations) {
                    if (o[0] <= s.dx() && o[1] <= s.dy() && o[2] <= s.dz()) {
                        int cap = (s.dx() / o[0]) * (s.dy() / o[1]) * (s.dz() / o[2]);
                        if (cap > best_in_s) best_in_s = cap;
                    }
                }
                max_copies += best_in_s;
                if (max_copies >= rem[t]) { max_copies = rem[t]; break; }
            }
            if (max_copies > 0) {
                fit_item_vol += int64_t(max_copies) * it.vol;
                if (fit_item_vol >= sum_sp_vol) return sum_sp_vol;
            }
        }
        return std::min(sum_sp_vol, fit_item_vol);
    }

    void dfs(std::vector<Space> spaces,
             std::vector<PlacedCuboid> placed,
             std::vector<int>& rem,
             std::vector<Box>& cur_extra,
             int64_t cur_vol,
             int64_t free_container_vol,
             uint64_t geo_hash) {
        if (++nodes > node_limit || ((nodes & 255) == 0 && Clock::now() >= deadline)) return;

        if (cur_vol > best_extra_vol) {
            best_extra_vol = cur_vol;
            best_extra = cur_extra;
        }

        int64_t ub = compute_upper_bound(spaces, rem, free_container_vol);
        if (cur_vol + ub <= best_extra_vol) return;

        uint64_t sh = node_state_hash(rem, geo_hash);
        auto it_tt = tt.find(sh);
        if (it_tt != tt.end() && it_tt->second >= cur_vol) return;
        if (tt.size() < 200000) tt[sh] = cur_vol;

        const int K = static_cast<int>(inst.items.size());
        int best_sidx = -1;
        int best_n_fits = std::numeric_limits<int>::max();
        std::vector<Space> alive;
        alive.reserve(spaces.size());

        for (size_t si = 0; si < spaces.size(); ++si) {
            const Space& sp = spaces[si];
            int cnt_fits = 0;
            for (int t = 0; t < K; ++t) {
                if (rem[t] <= 0) continue;
                for (const auto& o : inst.items[t].orientations) {
                    if (o[0] <= sp.dx() && o[1] <= sp.dy() && o[2] <= sp.dz()) ++cnt_fits;
                }
            }
            if (cnt_fits > 0) {
                int new_idx = static_cast<int>(alive.size());
                alive.push_back(sp);
                if (cnt_fits < best_n_fits ||
                    (cnt_fits == best_n_fits && sp.vol() < alive[best_sidx].vol())) {
                    best_n_fits = cnt_fits;
                    best_sidx = new_idx;
                }
            }
        }

        if (best_sidx < 0) return;
        spaces = std::move(alive);
        const Space sp = spaces[best_sidx];

        std::vector<SingleMove> moves;
        moves.reserve(size_t(best_n_fits) * 2 + 8);
        SpaceAnchor anc = compute_space_anchor(inst, sp, 0);

        for (int t = 0; t < K; ++t) {
            if (rem[t] <= 0) continue;
            const auto& it = inst.items[t];
            for (const auto& o : it.orientations) {
                if (o[0] > sp.dx() || o[1] > sp.dy() || o[2] > sp.dz()) continue;
                int ex = (o[0] == sp.dx()) + (o[1] == sp.dy()) + (o[2] == sp.dz());
                int ceil_hit = (sp.z1 + o[2] >= inst.H - 4) ? 2 : 0;
                std::array<int, 2> xs = {sp.x1, sp.x2 - o[0]};
                std::array<int, 2> ys = {sp.y1, sp.y2 - o[1]};
                int nxs = (xs[0] == xs[1]) ? 1 : 2;
                int nys = (ys[0] == ys[1]) ? 1 : 2;
                int corner_cap = (best_n_fits <= 14) ? 4 : 1;
                int emitted = 0;
                for (int c_ord = 0; c_ord < 4 && emitted < corner_cap; ++c_ord) {
                    int cid = (c_ord == 0) ? anc.corner_id : ((anc.corner_id + c_ord) & 3);
                    int ix = cid & 1, iy = (cid >> 1) & 1;
                    if (ix >= nxs || iy >= nys) continue;
                    int ox = xs[ix], oy = ys[iy], oz = sp.z1;
                    int wall_hits = (ox == 0) + (ox + o[0] == inst.L) +
                                    (oy == 0) + (oy + o[1] == inst.W) +
                                    (oz == 0) + (oz + o[2] == inst.H);
                    int64_t sc = it.vol * (10 + 3 * ex + wall_hits + ceil_hit);
                    moves.push_back({t, int16_t(ox), int16_t(oy), int16_t(oz),
                                     int16_t(o[0]), int16_t(o[1]), int16_t(o[2]),
                                     it.vol, sc});
                    ++emitted;
                }
            }
        }

        std::sort(moves.begin(), moves.end(), [](const SingleMove& a, const SingleMove& b) {
            if (a.score != b.score) return a.score > b.score;
            return a.vol > b.vol;
        });

        size_t max_br = (cur_extra.size() < 4) ? 16 : 8;
        if (moves.size() > max_br) moves.resize(max_br);

        for (const auto& mv : moves) {
            if (nodes > node_limit || Clock::now() >= deadline) return;
            rem[mv.type_idx] -= 1;
            int mdx, mdy, mdz;
            min_remaining_dims(inst, rem, mdx, mdy, mdz);

            std::vector<Space> nspaces = spaces;
            std::vector<PlacedCuboid> nplaced = placed;
            update_spaces_fs(inst, nspaces, nplaced,
                             mv.dx, mv.dy, mv.dz, mv.dx, mv.dy,
                             mv.ox, mv.oy, mv.oz, mdx, mdy, mdz);

            cur_extra.push_back({mv.type_idx, inst.items[mv.type_idx].id,
                                 mv.ox, mv.oy, mv.oz, mv.dx, mv.dy, mv.dz});
            uint64_t nh = geo_hash ^ splitmix64((uint64_t(uint16_t(mv.type_idx)) << 48) ^
                                                (uint64_t(uint16_t(mv.ox)) << 32) ^
                                                (uint64_t(uint16_t(mv.oy)) << 16) ^
                                                uint64_t(uint16_t(mv.oz)) ^
                                                (uint64_t(uint16_t(mv.dx)) * 1000003ULL) ^
                                                (uint64_t(uint16_t(mv.dy)) * 10007ULL));
            dfs(std::move(nspaces), std::move(nplaced), rem, cur_extra,
                cur_vol + mv.vol, free_container_vol - mv.vol, nh);
            cur_extra.pop_back();
            rem[mv.type_idx] += 1;
        }

        if (spaces.size() > 1 && nodes <= node_limit && Clock::now() < deadline) {
            std::vector<Space> skip_spaces;
            skip_spaces.reserve(spaces.size() - 1);
            for (int i = 0; i < static_cast<int>(spaces.size()); ++i) {
                if (i != best_sidx) skip_spaces.push_back(spaces[i]);
            }
            if (cur_vol + compute_upper_bound(skip_spaces, rem, free_container_vol) > best_extra_vol) {
                dfs(std::move(skip_spaces), std::move(placed), rem, cur_extra,
                    cur_vol, free_container_vol, geo_hash ^ 0x9e3779b97f4a7c15ULL);
            }
        }
    }
};

bool exact_void_closure(const Instance& inst, Solution& sol,
                        TimePoint deadline, uint64_t node_limit, Telemetry& tel) {
    int64_t upper_b = std::min(inst.container_vol, inst.total_item_vol);
    if (sol.boxes.empty() || sol.vol >= upper_b || Clock::now() >= deadline) return false;

    std::vector<int> rem = compute_rem_from_boxes(inst, sol.boxes);
    int mdx, mdy, mdz;
    min_remaining_dims(inst, rem, mdx, mdy, mdz);
    if (mdx > inst.L) return false;

    std::vector<Space> spaces;
    std::vector<PlacedCuboid> placed;
    rebuild_exact_spaces_from_boxes(inst, sol.boxes, mdx, mdy, mdz, spaces, placed);
    if (spaces.empty()) return false;

    ExactBnBSolver solver(inst, deadline, node_limit);
    std::vector<Box> cur_extra;
    solver.dfs(spaces, placed, rem, cur_extra, 0, inst.container_vol - sol.vol, 0ULL);
    tel.bnb_nodes += solver.nodes;

    if (solver.best_extra_vol > 0) {
        std::vector<Box> cand = sol.boxes;
        for (const auto& p : solver.best_extra) cand.push_back(p);
        int64_t vchk = 0;
        if (verify_packing_exact(inst, cand, &vchk) && vchk == sol.vol + solver.best_extra_vol && vchk > sol.vol) {
            sol.vol = vchk;
            sol.boxes = std::move(cand);
            sol.rem = compute_rem_from_boxes(inst, sol.boxes);
            sol.hash = hash_boxes(sol.boxes);
            ++tel.bnb_improvements;
            return true;
        }
    }
    return false;
}

// ============================================================================
// DAG-Leaf Micro-Swap Polish (Angle B Pillar + Exact B&B Boost)
// ============================================================================

bool leaf_micro_swap_polish(const Instance& inst, Solution& sol, TimePoint deadline, Telemetry& tel) {
    int64_t upper_b = std::min(inst.container_vol, inst.total_item_vol);
    if (sol.boxes.size() < 2 || sol.vol >= upper_b || Clock::now() >= deadline) return false;

    bool any_improved = false;
    bool improved = true;
    int passes = 0;
    while (improved && passes < 3 && Clock::now() < deadline && sol.vol < upper_b) {
        improved = false;
        ++passes;
        SupportDAG dag = build_support_dag(sol.boxes);
        std::vector<int> leaves;
        for (int i = 0; i < static_cast<int>(sol.boxes.size()); ++i) {
            if (dag.out_deg[i] == 0) leaves.push_back(i);
        }
        std::sort(leaves.begin(), leaves.end(), [&](int a, int b) {
            int64_t ha = int64_t(sol.boxes[a].dx) * sol.boxes[a].dy * (inst.H - sol.boxes[a].z2());
            int64_t hb = int64_t(sol.boxes[b].dx) * sol.boxes[b].dy * (inst.H - sol.boxes[b].z2());
            return ha > hb;
        });

        EvalParams ep;
        ep.alpha_cs = 3.5; ep.beta_loss = 1.0; ep.gamma_nbox = 0.15;
        ep.flush_bonus = 0.22; ep.dead_pen = 0.22; ep.ceil_gap_pen = 0.12;
        ep.deck_bonus = 0.10; ep.scarcity_w = 0.0; ep.space_rule = 4;
        ep.exact_post_vloss = false; ep.try_best_corner = true; ep.use_dual = false;

        for (int li : leaves) {
            if (Clock::now() >= deadline) break;
            std::vector<Box> kept;
            kept.reserve(sol.boxes.size() - 1);
            int64_t kept_vol = 0;
            for (int i = 0; i < static_cast<int>(sol.boxes.size()); ++i) {
                if (i == li) continue;
                kept.push_back(sol.boxes[i]);
                kept_vol += sol.boxes[i].vol();
            }
            std::vector<int> rem = compute_rem_from_boxes(inst, kept);
            int mdx, mdy, mdz;
            min_remaining_dims(inst, rem, mdx, mdy, mdz);
            if (mdx > inst.L) continue;

            SearchNode node;
            node.rem = rem;
            node.packed_vol = kept_vol;
            rebuild_exact_spaces_from_boxes(inst, kept, mdx, mdy, mdz, node.spaces, node.placed);
            if (node.spaces.empty()) continue;

            // Fast exact B&B on the single-leaf vacancy (can pack 2+ smaller boxes in place of 1!)
            auto bdl = std::min(deadline, Clock::now() + std::chrono::milliseconds(15));
            ExactBnBSolver bnb(inst, bdl, 8000);
            bnb.best_extra_vol = sol.vol - kept_vol;
            std::vector<Box> cur_extra;
            bnb.dfs(node.spaces, node.placed, rem, cur_extra, 0, inst.container_vol - kept_vol, 0ULL);
            tel.bnb_nodes += bnb.nodes;

            if (!bnb.best_extra.empty() && kept_vol + bnb.best_extra_vol > sol.vol) {
                std::vector<Box> cand = kept;
                for (const auto& p : bnb.best_extra) cand.push_back(p);
                int64_t vchk = 0;
                if (verify_packing_exact(inst, cand, &vchk) && vchk > sol.vol) {
                    sol.boxes = std::move(cand);
                    sol.vol = vchk;
                    sol.rem = compute_rem_from_boxes(inst, sol.boxes);
                    sol.hash = hash_boxes(sol.boxes);
                    improved = true;
                    any_improved = true;
                    break;
                }
            }
        }
    }
    return any_improved;
}

// ============================================================================
// Gravity-Consistent Box-Level Destroy Operators (D1..D6, Angle B Pillar)
// ============================================================================

struct DestroyedState {
    std::vector<Box> kept;
    int64_t kept_vol = 0;
    int removed_count = 0;
    int orig_count = 0;
    bool valid = false;
};

void apply_rigid_x_shift_to_zero(std::vector<Box>& kept) {
    if (kept.empty()) return;
    int16_t min_x = kept[0].x;
    for (const auto& b : kept) min_x = std::min(min_x, b.x);
    if (min_x > 0) for (auto& b : kept) b.x = int16_t(b.x - min_x);
}

void apply_rigid_y_shift_to_zero(std::vector<Box>& kept) {
    if (kept.empty()) return;
    int16_t min_y = kept[0].y;
    for (const auto& b : kept) min_y = std::min(min_y, b.y);
    if (min_y > 0) for (auto& b : kept) b.y = int16_t(b.y - min_y);
}

void apply_mirror_x(const Instance& inst, std::vector<Box>& kept) {
    for (auto& b : kept) b.x = int16_t(inst.L - b.x2());
}

void apply_mirror_y(const Instance& inst, std::vector<Box>& kept) {
    for (auto& b : kept) b.y = int16_t(inst.W - b.y2());
}

void apply_interior_x_slide(std::vector<Box>& kept, int xa, int xb) {
    int max_left_x2 = 0, min_right_x1 = 1000000;
    bool has_right = false;
    for (const auto& b : kept) {
        if (b.x2() <= xa) max_left_x2 = std::max(max_left_x2, b.x2());
        else if (b.x >= xb) { min_right_x1 = std::min(min_right_x1, int(b.x)); has_right = true; }
        else return;
    }
    if (!has_right) return;
    int shift = min_right_x1 - max_left_x2;
    if (shift > 0) for (auto& b : kept) if (b.x >= xb) b.x = int16_t(b.x - shift);
}

void apply_interior_y_slide(std::vector<Box>& kept, int ya, int yb) {
    int max_left_y2 = 0, min_right_y1 = 1000000;
    bool has_right = false;
    for (const auto& b : kept) {
        if (b.y2() <= ya) max_left_y2 = std::max(max_left_y2, b.y2());
        else if (b.y >= yb) { min_right_y1 = std::min(min_right_y1, int(b.y)); has_right = true; }
        else return;
    }
    if (!has_right) return;
    int shift = min_right_y1 - max_left_y2;
    if (shift > 0) for (auto& b : kept) if (b.y >= yb) b.y = int16_t(b.y - shift);
}

DestroyedState run_destroy_operator(const Instance& inst, const Solution& curr,
                                    const SupportDAG& dag, int op_id,
                                    std::mt19937_64& rng, bool strong_kick) {
    DestroyedState out;
    const int n = static_cast<int>(curr.boxes.size());
    out.orig_count = n;
    if (n < 3) return out;

    const bool low_k = (inst.items.size() <= 15);
    double min_frac = strong_kick ? (low_k ? 0.28 : 0.20) : (low_k ? 0.12 : 0.08);
    double max_frac = strong_kick ? (low_k ? 0.85 : 0.78) : (low_k ? 0.76 : 0.65);
    std::uniform_real_distribution<double> U(0.0, 1.0);

    auto grow_closed_set = [&](const std::vector<int>& ranked_boxes, int target_rm, int max_rm,
                               std::vector<uint8_t>& removed) {
        std::fill(removed.begin(), removed.end(), 0);
        int cur_rm = 0;
        std::vector<uint8_t> trial(n, 0);
        for (int idx : ranked_boxes) {
            if (removed[idx]) continue;
            trial = removed;
            trial[idx] = 1;
            close_support_dag(dag, trial);
            int next_rm = 0;
            for (uint8_t r : trial) next_rm += r;
            if (next_rm <= max_rm || cur_rm < 2) {
                removed.swap(trial);
                cur_rm = next_rm;
                if (cur_rm >= target_rm) break;
            }
        }
    };

    std::vector<Space> empty_spaces;
    if (op_id == 0 || op_id == 1) {
        std::vector<PlacedCuboid> dummy_placed;
        rebuild_exact_spaces_from_boxes(inst, curr.boxes, 8, 8, 8, empty_spaces, dummy_placed);
    }

    for (int attempt = 0; attempt < 5; ++attempt) {
        std::vector<uint8_t> removed(n, 0);
        int slide_mode = 0;
        int slab_a = 0, slab_b = 0;
        double scale = (attempt == 0) ? 1.0 : std::pow(0.75, attempt);

        if (op_id == 0) {
            // D1: Ceiling-Headspace Targeted Ruin
            std::vector<Space> ceil_voids;
            for (const auto& s : empty_spaces) {
                if (s.z2 == inst.H && s.dz() >= 10) ceil_voids.push_back(s);
            }
            int cx = inst.L / 2, cy = inst.W / 2, cz = inst.H / 2;
            if (!ceil_voids.empty()) {
                std::vector<double> wts(ceil_voids.size());
                double sum_w = 0.0;
                for (size_t i = 0; i < ceil_voids.size(); ++i) {
                    double w = std::pow(double(std::max<int64_t>(1, ceil_voids[i].vol())), 1.4);
                    wts[i] = w;
                    sum_w += w;
                }
                double pick = U(rng) * sum_w;
                size_t vi = 0;
                for (; vi + 1 < ceil_voids.size(); ++vi) {
                    pick -= wts[vi];
                    if (pick <= 0.0) break;
                }
                const Space& v = ceil_voids[vi];
                cx = (int(v.x1) + int(v.x2)) / 2;
                cy = (int(v.y1) + int(v.y2)) / 2;
                cz = int(v.z1);
            } else {
                int best_l = 0;
                int64_t best_hw = -1;
                for (int i = 0; i < n; ++i) {
                    if (dag.out_deg[i] == 0) {
                        int64_t hw = int64_t(curr.boxes[i].dx) * curr.boxes[i].dy * (inst.H - curr.boxes[i].z2());
                        if (hw > best_hw) { best_hw = hw; best_l = i; }
                    }
                }
                const auto& b = curr.boxes[best_l];
                cx = (int(b.x) + b.x2()) / 2;
                cy = (int(b.y) + b.y2()) / 2;
                cz = b.z2();
            }

            bool deep_tower = (U(rng) < 0.45);
            std::vector<std::pair<int, int>> dists;
            dists.reserve(n);
            for (int i = 0; i < n; ++i) {
                const auto& b = curr.boxes[i];
                int mx = (int(b.x) + b.x2()) / 2;
                int my = (int(b.y) + b.y2()) / 2;
                int dxy = std::abs(mx - cx) + std::abs(my - cy);
                int dz = deep_tower ? (std::abs(int(b.z2()) - cz) / 3) : std::max(0, cz - int(b.z2()));
                int z_pen = deep_tower ? 0 : (b.z < inst.H / 3 ? 120 : 0);
                dists.push_back({dxy + dz + z_pen, i});
            }
            std::sort(dists.begin(), dists.end());
            std::vector<int> ranked;
            ranked.reserve(n);
            for (const auto& [d, idx] : dists) ranked.push_back(idx);

            double tfrac = strong_kick ? (0.30 + 0.25 * U(rng)) : (0.14 + 0.24 * U(rng));
            int target_rm = std::max(3, int(n * tfrac));
            int max_rm = std::max(target_rm + 6, int(n * max_frac));
            grow_closed_set(ranked, target_rm, max_rm, removed);
        } else if (op_id == 1) {
            // D2: Void-Targeted Cavity Destroy
            if (empty_spaces.empty()) {
                op_id = 5;
            } else {
                std::vector<double> wts(empty_spaces.size());
                double sum_w = 0.0;
                for (size_t i = 0; i < empty_spaces.size(); ++i) {
                    double w = std::pow(double(std::max<int64_t>(1, empty_spaces[i].vol())), 1.35);
                    wts[i] = w;
                    sum_w += w;
                }
                double pick = U(rng) * sum_w;
                size_t vi = 0;
                for (; vi + 1 < empty_spaces.size(); ++vi) {
                    pick -= wts[vi];
                    if (pick <= 0.0) break;
                }
                const Space& v = empty_spaces[vi];
                std::vector<std::pair<int, int>> dists;
                dists.reserve(n);
                for (int i = 0; i < n; ++i) {
                    const auto& b = curr.boxes[i];
                    int dx = std::max({0, int(v.x1) - b.x2(), int(b.x) - int(v.x2)});
                    int dy = std::max({0, int(v.y1) - b.y2(), int(b.y) - int(v.y2)});
                    int dz_below = std::max(0, int(v.z1) - b.z2());
                    int dz_above = std::max(0, int(b.z) - int(v.z2));
                    int d = dx + dy + (dz_below / 2) + dz_above * 2;
                    dists.push_back({d, i});
                }
                std::sort(dists.begin(), dists.end());
                std::vector<int> ranked;
                ranked.reserve(n);
                for (const auto& [d, idx] : dists) ranked.push_back(idx);

                double tfrac = strong_kick ? (0.30 + 0.25 * U(rng)) : (0.14 + 0.26 * U(rng));
                int target_rm = std::max(3, int(n * tfrac));
                int max_rm = std::max(target_rm + 6, int(n * max_frac));
                grow_closed_set(ranked, target_rm, max_rm, removed);
            }
        }
        if (op_id == 2) {
            // D3: X-Slice Wall Destroy + Rigid Wall Shift Compaction & Optional X-Mirroring
            int sub = int(rng() % 3);
            double frac = (strong_kick ? (0.14 + 0.22 * U(rng)) : (0.06 + 0.20 * U(rng))) * scale;
            int w = std::max(15, int(inst.L * frac));
            if (sub == 0) {
                slab_a = 0; slab_b = std::min(inst.L - 1, w);
                if (U(rng) < 0.80) slide_mode = 1;
            } else if (sub == 1) {
                slab_a = std::max(1, inst.L - w); slab_b = inst.L;
            } else {
                int max_a = std::max(1, inst.L - w - 1);
                slab_a = 1 + int(rng() % max_a);
                slab_b = std::min(inst.L - 1, slab_a + w);
                if (U(rng) < 0.60) slide_mode = 3;
            }
            for (int i = 0; i < n; ++i) {
                const auto& b = curr.boxes[i];
                if (b.x < slab_b && slab_a < b.x2()) removed[i] = 1;
            }
        } else if (op_id == 3) {
            // D4: Y-Slice Wall Destroy + Rigid Wall Shift Compaction & Optional Y-Mirroring
            int sub = int(rng() % 3);
            double frac = (strong_kick ? (0.14 + 0.24 * U(rng)) : (0.08 + 0.22 * U(rng))) * scale;
            int w = std::max(15, int(inst.W * frac));
            if (sub == 0) {
                slab_a = 0; slab_b = std::min(inst.W - 1, w);
                if (U(rng) < 0.80) slide_mode = 2;
            } else if (sub == 1) {
                slab_a = std::max(1, inst.W - w); slab_b = inst.W;
            } else {
                int max_a = std::max(1, inst.W - w - 1);
                slab_a = 1 + int(rng() % max_a);
                slab_b = std::min(inst.W - 1, slab_a + w);
                if (U(rng) < 0.60) slide_mode = 4;
            }
            for (int i = 0; i < n; ++i) {
                const auto& b = curr.boxes[i];
                if (b.y < slab_b && slab_a < b.y2()) removed[i] = 1;
            }
        } else if (op_id == 4) {
            // D5: Horizontal Z-Deck Peel (full or half-container upper deck)
            std::unordered_map<int, int64_t> z_area;
            for (const auto& b : curr.boxes) {
                int zt = b.z2();
                if (zt >= int(inst.H * 0.22) && zt <= int(inst.H * 0.80)) {
                    z_area[zt] += int64_t(b.dx) * b.dy;
                }
            }
            int z_cut = int(inst.H * (0.30 + 0.46 * U(rng)));
            if (!z_area.empty() && U(rng) < 0.85) {
                double sum_a = 0.0;
                std::vector<std::pair<int, double>> zs;
                for (const auto& [z, a] : z_area) {
                    double w = double(a);
                    zs.push_back({z, w});
                    sum_a += w;
                }
                double pick = U(rng) * sum_a;
                for (const auto& [z, w] : zs) {
                    pick -= w;
                    if (pick <= 0.0) { z_cut = z; break; }
                }
            }
            bool half_deck = (!strong_kick && U(rng) < 0.35);
            int half_x = int(inst.L * (0.35 + 0.30 * U(rng)));
            bool take_right = (rng() & 1);
            for (int i = 0; i < n; ++i) {
                const auto& b = curr.boxes[i];
                if (b.z >= z_cut) {
                    if (!half_deck) removed[i] = 1;
                    else {
                        int mx = (int(b.x) + b.x2()) / 2;
                        if ((take_right && mx >= half_x) || (!take_right && mx <= half_x)) removed[i] = 1;
                    }
                }
            }
        } else if (op_id == 5) {
            // D6: Low-Density Vertical Tower / Column Ruin
            int best_x1 = 0, best_x2 = 1, best_y1 = 0, best_y2 = 1;
            double lowest_dens = 2.0;
            for (int s = 0; s < 8; ++s) {
                int cw = std::max(25, int(inst.L * (0.14 + 0.22 * U(rng)) * scale));
                int cd = std::max(25, int(inst.W * (0.24 + 0.30 * U(rng)) * scale));
                int cx1 = (inst.L > cw) ? int(rng() % (inst.L - cw + 1)) : 0;
                int cy1 = (inst.W > cd) ? int(rng() % (inst.W - cd + 1)) : 0;
                int cx2 = cx1 + cw, cy2 = cy1 + cd;
                int64_t col_vol = int64_t(cw) * cd * inst.H;
                int64_t in_vol = 0;
                for (const auto& b : curr.boxes) {
                    int ox1 = std::max(cx1, int(b.x)), ox2 = std::min(cx2, b.x2());
                    if (ox1 >= ox2) continue;
                    int oy1 = std::max(cy1, int(b.y)), oy2 = std::min(cy2, b.y2());
                    if (oy1 >= oy2) continue;
                    in_vol += int64_t(ox2 - ox1) * (oy2 - oy1) * b.dz;
                }
                double dens = double(in_vol) / double(std::max<int64_t>(1, col_vol));
                if (dens < lowest_dens) {
                    lowest_dens = dens;
                    best_x1 = cx1; best_x2 = cx2; best_y1 = cy1; best_y2 = cy2;
                }
            }
            int col_mx = (best_x1 + best_x2) / 2;
            int col_my = (best_y1 + best_y2) / 2;
            std::vector<std::pair<int, int>> dists;
            dists.reserve(n);
            for (int i = 0; i < n; ++i) {
                const auto& b = curr.boxes[i];
                int mx = (int(b.x) + b.x2()) / 2;
                int my = (int(b.y) + b.y2()) / 2;
                int d = std::abs(mx - col_mx) + std::abs(my - col_my) + (b.z > 0 ? 15 : 0);
                dists.push_back({d, i});
            }
            std::sort(dists.begin(), dists.end());
            std::vector<int> ranked;
            ranked.reserve(n);
            for (const auto& [d, idx] : dists) ranked.push_back(idx);
            double tfrac = strong_kick ? (0.30 + 0.25 * U(rng)) : (0.14 + 0.24 * U(rng));
            int target_rm = std::max(3, int(n * tfrac));
            int max_rm = std::max(target_rm + 6, int(n * max_frac));
            grow_closed_set(ranked, target_rm, max_rm, removed);
        }

        // Enforce 100% Gravity-Consistent Support-DAG Upward Transitive Closure!
        close_support_dag(dag, removed);

        int rm_cnt = 0;
        for (uint8_t r : removed) rm_cnt += r;
        double rm_frac = double(rm_cnt) / double(n);

        if (rm_cnt >= 2 && rm_cnt < n &&
            (attempt == 4 || (rm_frac >= min_frac && rm_frac <= max_frac))) {
            out.kept.clear();
            out.kept.reserve(n - rm_cnt);
            out.kept_vol = 0;
            for (int i = 0; i < n; ++i) {
                if (!removed[i]) {
                    out.kept.push_back(curr.boxes[i]);
                    out.kept_vol += curr.boxes[i].vol();
                }
            }
            if (slide_mode == 1) {
                apply_rigid_x_shift_to_zero(out.kept);
                if (U(rng) < 0.30) apply_mirror_x(inst, out.kept);
            } else if (slide_mode == 2) {
                apply_rigid_y_shift_to_zero(out.kept);
                if (U(rng) < 0.30) apply_mirror_y(inst, out.kept);
            } else if (slide_mode == 3) {
                apply_interior_x_slide(out.kept, slab_a, slab_b);
            } else if (slide_mode == 4) {
                apply_interior_y_slide(out.kept, slab_a, slab_b);
            }
            out.removed_count = rm_cnt;
            out.valid = true;
            return out;
        }
    }
    return out;
}

// ============================================================================
// Phase 2: Unified Gravity-Consistent ALNS + Exact Residual-Cavity B&B Engine
// ============================================================================

void run_unified_lns_bnb(const Instance& inst,
                         Solution& best_global,
                         std::vector<Solution>& elite_pool,
                         std::vector<double>& dual_w,
                         TimePoint total_deadline,
                         uint64_t base_seed,
                         Telemetry& tel) {
    const int64_t upper_b = std::min(inst.container_vol, inst.total_item_vol);
    if (best_global.boxes.empty() || best_global.vol >= upper_b || Clock::now() >= total_deadline) return;

    // Step 2A: Initial Exact Residual-Cavity B&B on best_global & top elites from Phase 1
    {
        exact_void_closure(inst, best_global,
                           std::min(total_deadline, Clock::now() + std::chrono::milliseconds(220)),
                           150000, tel);
        for (size_t i = 0; i < std::min<size_t>(elite_pool.size(), 3) && Clock::now() < total_deadline; ++i) {
            if (elite_pool[i].vol + inst.container_vol / 100 < best_global.vol) continue;
            Solution cand = elite_pool[i];
            if (exact_void_closure(inst, cand,
                                   std::min(total_deadline, Clock::now() + std::chrono::milliseconds(140)),
                                   90000, tel)) {
                elite_pool[i] = cand;
                if (cand.vol > best_global.vol) best_global = cand;
            }
        }
        if (Clock::now() < total_deadline && best_global.vol < upper_b) {
            auto ldl = std::min(total_deadline, Clock::now() + std::chrono::milliseconds(200));
            if (leaf_micro_swap_polish(inst, best_global, ldl, tel)) tel.leaf_polish_gains++;
        }
        add_to_elite_pool(elite_pool, best_global, 6);
    }
    tel.vol_after_init_bnb = best_global.vol;

    if (Clock::now() >= total_deadline || best_global.vol >= upper_b) return;

    // Reserve final 150ms for endgame Exact B&B + Leaf Polish
    auto lns_deadline = total_deadline - std::chrono::milliseconds(150);
    if (lns_deadline <= Clock::now()) lns_deadline = total_deadline;

    std::mt19937_64 rng(base_seed ^ uint64_t(inst.inst_idx * 2654435761ULL));
    std::uniform_real_distribution<double> U(0.0, 1.0);

    // Prior weights informed by Angle B's operator telemetry (D1 + D6 = 68.6% of LNS gains)
    tel.ops[0].weight = 1.5; // D1_ceil_headspace
    tel.ops[1].weight = 1.0; // D2_void_cavity
    tel.ops[2].weight = 1.1; // D3_x_slice_shift
    tel.ops[3].weight = 1.1; // D4_y_slice_shift
    tel.ops[4].weight = 1.2; // D5_z_deck_peel
    tel.ops[5].weight = 1.3; // D6_lowdens_tower

    // Diverse cavity-repair evaluator profiles combining Angle A (deck/ceiling/dual) + Angle B (cavity-first/4-corner)
    std::vector<EvalParams> repair_eps;
    {
        EvalParams e0; // Cavity-first + Deck/Ceiling + CS^4 + Best corner
        e0.alpha_cs = 4.0; e0.beta_loss = 1.0; e0.gamma_nbox = 0.18; e0.p_near = 0.04;
        e0.flush_bonus = 0.25; e0.dead_pen = 0.26; e0.ceil_gap_pen = 0.14; e0.deck_bonus = 0.12;
        e0.scarcity_w = 0.22; e0.space_rule = 4; e0.exact_post_vloss = true; e0.try_best_corner = true;
        e0.use_deck_shaping = true; e0.use_dual = false;
        repair_eps.push_back(e0);

        EvalParams e1 = e0; // Araya 4-corner + Dual-weighted + CS^3.5
        e1.alpha_cs = 3.5; e1.space_rule = 2; e1.use_dual = true; e1.noise = 0.02;
        repair_eps.push_back(e1);

        EvalParams e2 = e0; // Manhattan corner + Strong Ceiling/Deck + Dual-weighted
        e2.alpha_cs = 3.5; e2.space_rule = 0; e2.use_dual = true; e2.flush_bonus = 0.28; e2.noise = 0.015;
        repair_eps.push_back(e2);

        EvalParams e3 = e0; // Floor-up deck consolidation + CS^4
        e3.alpha_cs = 4.0; e3.space_rule = 1; e3.use_dual = false; e3.flush_bonus = 0.30; e3.noise = 0.02;
        repair_eps.push_back(e3);

        EvalParams e4 = e0; // Tightest min_dim first + CS^3
        e4.alpha_cs = 3.0; e4.space_rule = 3; e4.use_dual = false; e4.noise = 0.03;
        repair_eps.push_back(e4);
    }

    Solution curr = best_global;
    SupportDAG curr_dag = build_support_dag(curr.boxes);
    int no_improve_streak = 0;
    size_t elite_cursor = 0;

    auto start_lns = Clock::now();
    double total_lns_sec = std::max(0.1, std::chrono::duration<double>(lns_deadline - start_lns).count());
    const bool low_k = (inst.items.size() <= 15);

    while (Clock::now() < lns_deadline && best_global.vol < upper_b) {
        double elapsed_frac = std::min(1.0, std::chrono::duration<double>(Clock::now() - start_lns).count() / total_lns_sec);

        // Periodic restart from best_global or elite_pool if stuck
        if (no_improve_streak >= 8) {
            if (!elite_pool.empty() && U(rng) < 0.45) {
                curr = elite_pool[elite_cursor % elite_pool.size()];
                ++elite_cursor;
            } else {
                curr = best_global;
            }
            curr_dag = build_support_dag(curr.boxes);
            no_improve_streak = 0;
        }

        // Adaptive Roulette-Wheel ALNS Operator Selection
        double sum_w = 0.0;
        for (const auto& op : tel.ops) sum_w += std::max(0.25, op.weight);
        double pick = U(rng) * sum_w;
        int op_id = 0;
        for (; op_id < 5; ++op_id) {
            pick -= std::max(0.25, tel.ops[op_id].weight);
            if (pick <= 0.0) break;
        }

        bool strong_kick = (no_improve_streak >= 4);
        DestroyedState ds = run_destroy_operator(inst, curr, curr_dag, op_id, rng, strong_kick);
        if (!ds.valid) continue;

        tel.lns_iters++;
        tel.ops[op_id].attempts++;

        std::vector<int> rem = compute_rem_from_boxes(inst, ds.kept);
        int mdx, mdy, mdz;
        min_remaining_dims(inst, rem, mdx, mdy, mdz);
        if (mdx > inst.L) continue;

        SearchNode partial;
        partial.rem = rem;
        partial.packed_vol = ds.kept_vol;
        rebuild_exact_spaces_from_boxes(inst, ds.kept, mdx, mdy, mdz, partial.spaces, partial.placed);
        if (partial.spaces.empty()) continue;

        int64_t free_vol = inst.container_vol - ds.kept_vol;
        int64_t rem_item_vol = 0;
        for (size_t t = 0; t < inst.items.size(); ++t) rem_item_vol += int64_t(rem[t]) * inst.items[t].vol;
        double tol_frac = 0.0025 * (1.0 - 0.65 * elapsed_frac);
        int64_t tol_vol = int64_t(double(inst.container_vol) * tol_frac);
        if (ds.kept_vol + std::min(free_vol, rem_item_vol) < best_global.vol - tol_vol) {
            no_improve_streak++;
            continue;
        }

        int maxL = 0, maxW = 0, maxH = 0;
        for (const auto& s : partial.spaces) {
            maxL = std::max(maxL, s.dx());
            maxW = std::max(maxW, s.dy());
            maxH = std::max(maxH, s.dz());
        }

        int lib_mode = tel.lns_iters % 3;
        double c_fill = (lib_mode == 0) ? (low_k ? 0.998 : 0.980) : (lib_mode == 1 ? 0.970 : 0.955);
        double c_af   = (lib_mode == 0) ? (low_k ? 0.95  : 0.90)  : (lib_mode == 1 ? 0.85  : 0.78);
        bool c_near   = (lib_mode != 0);
        int c_lvls    = (ds.removed_count <= 20) ? 2 : 3;
        int c_maxb    = (ds.removed_count <= 20) ? 1800 : 2800;

        BlockLibrary clib = generate_fs_deck_blocks(inst, rem, c_fill, c_maxb, c_lvls,
                                                    maxL, maxW, maxH, &partial.spaces, c_near, c_af);
        if (clib.meta.empty()) continue;
        clib.update_dual_volumes(inst, dual_w);

        // Well-budgeted deep cavity repair (420-1200ms/iter, zero thrashing!)
        int64_t iter_ms = strong_kick
            ? std::clamp<int64_t>(620 + ds.removed_count * 12, 700, 1250)
            : std::clamp<int64_t>(360 + ds.removed_count * 10, 420, 920);
        auto iter_dl = std::min(lns_deadline, Clock::now() + std::chrono::milliseconds(iter_ms));

        Solution cand;
        cand.vol = ds.kept_vol;

        int bw = low_k ? std::clamp(28 + ds.removed_count, 28, 72)
                       : std::clamp(16 + ds.removed_count / 2, 16, 44);
        int brf = low_k ? 10 : 8;

        // Pass 0 & Pass 1: Hybrid Structural/VCS Elite-Path BSG Repair
        int64_t bsg_budget = (ds.removed_count <= 26) ? (iter_ms * 82 / 100) : iter_ms;
        auto bsg_dl = std::min(iter_dl, Clock::now() + std::chrono::milliseconds(bsg_budget));
        for (int r = 0; r < 2 && Clock::now() < bsg_dl && cand.vol < upper_b; ++r) {
            auto sub_dl = (r == 0)
                ? std::min(bsg_dl, Clock::now() + std::chrono::milliseconds(bsg_budget * 56 / 100))
                : bsg_dl;
            EvalParams ep = repair_eps[(tel.lns_iters + r * 2) % repair_eps.size()];
            uint64_t rseed = (r == 0 && (tel.lns_iters % 2 == 0))
                ? 0
                : splitmix64(base_seed + uint64_t(tel.lns_iters) * 1000003ULL + uint64_t(r * 7919));
            if (rseed != 0 && ep.noise == 0.0) ep.noise = 0.025;
            if (rseed == 0) ep.noise = 0.0;
            run_bsg_wave(inst, clib, partial, bw, brf, ep, sub_dl, tel,
                         cand, nullptr, &ds.kept, nullptr, rseed);
        }

        // Pass 2: Exact Residual-Cavity DFS B&B completion when cavity is tractable & promising!
        if (ds.removed_count <= 26 && Clock::now() < iter_dl && best_global.vol < upper_b &&
            ds.kept_vol + std::min(free_vol, rem_item_vol) > std::max(cand.vol, best_global.vol)) {
            ExactBnBSolver bnb(inst, iter_dl, 80000);
            bnb.best_extra_vol = std::max(cand.vol, best_global.vol) - ds.kept_vol;
            std::vector<Box> cur_extra;
            bnb.dfs(partial.spaces, partial.placed, rem, cur_extra, 0, free_vol, 0ULL);
            tel.bnb_nodes += bnb.nodes;

            if (!bnb.best_extra.empty() && ds.kept_vol + bnb.best_extra_vol > cand.vol) {
                std::vector<Box> full = ds.kept;
                for (const auto& p : bnb.best_extra) full.push_back(p);
                int64_t vchk = 0;
                if (verify_packing_exact(inst, full, &vchk) && vchk == ds.kept_vol + bnb.best_extra_vol) {
                    cand.vol = vchk;
                    cand.boxes = std::move(full);
                    cand.rem = compute_rem_from_boxes(inst, cand.boxes);
                    cand.hash = hash_boxes(cand.boxes);
                    ++tel.bnb_improvements;
                }
            }
        }

        if (cand.boxes.empty()) {
            no_improve_streak++;
            tel.ops[op_id].weight = 0.95 * tel.ops[op_id].weight + 0.05 * 0.5;
            continue;
        }

        // Fast Exact B&B Void Closure on promising repairs
        int64_t near_gap = inst.container_vol / 200; // ~0.50%
        if ((cand.vol >= best_global.vol - near_gap || cand.vol >= curr.vol) && Clock::now() < lns_deadline) {
            auto vdl = std::min(lns_deadline, Clock::now() + std::chrono::milliseconds(60));
            exact_void_closure(inst, cand, vdl, 45000, tel);
        }

        // Notice run_bsg_wave may already have updated best_global, so compare against prev_best too!
        if (cand.vol > best_global.vol) {
            int64_t prev_best = best_global.vol;
            best_global = cand;
            if (Clock::now() < lns_deadline) {
                auto vdl = std::min(lns_deadline, Clock::now() + std::chrono::milliseconds(90));
                exact_void_closure(inst, best_global, vdl, 60000, tel);
                auto ldl = std::min(lns_deadline, Clock::now() + std::chrono::milliseconds(110));
                if (leaf_micro_swap_polish(inst, best_global, ldl, tel)) tel.leaf_polish_gains++;
            }
            int64_t gain = best_global.vol - prev_best;
            add_to_elite_pool(elite_pool, best_global, 6);
            update_dual_shadow_prices(inst, elite_pool, dual_w, 0.20);
            curr = best_global;
            curr_dag = build_support_dag(curr.boxes);
            no_improve_streak = 0;

            tel.lns_improvements++;
            tel.ops[op_id].improvements++;
            tel.ops[op_id].accepted++;
            tel.ops[op_id].total_gain_vol += gain;
            tel.ops[op_id].weight = 0.78 * tel.ops[op_id].weight + 0.22 * 4.5;
        } else if (cand.vol == best_global.vol && cand.hash != best_global.hash) {
            // Equal to global best (including case where run_bsg_wave just updated best_global!)
            curr = cand;
            curr_dag = build_support_dag(curr.boxes);
            add_to_elite_pool(elite_pool, cand, 6);
            tel.plateau_accepts++;
            tel.ops[op_id].accepted++;
            tel.ops[op_id].weight = 0.88 * tel.ops[op_id].weight + 0.12 * 1.8;
            no_improve_streak++;
        } else {
            bool accept = false;
            if (cand.vol >= curr.vol && cand.hash != curr.hash) {
                accept = true;
                if (cand.vol == curr.vol) tel.plateau_accepts++;
            } else if (cand.vol >= best_global.vol - tol_vol && cand.hash != curr.hash && U(rng) < 0.25) {
                accept = true;
            }

            if (accept) {
                curr = std::move(cand);
                curr_dag = build_support_dag(curr.boxes);
                tel.ops[op_id].accepted++;
                tel.ops[op_id].weight = 0.90 * tel.ops[op_id].weight + 0.10 * 1.4;
                if (curr.vol > best_global.vol - inst.container_vol / 1000) add_to_elite_pool(elite_pool, curr, 6);
            } else {
                tel.ops[op_id].weight = 0.94 * tel.ops[op_id].weight + 0.06 * 0.5;
            }
            no_improve_streak++;
        }
    }

    // Step 2C: Final Endgame Exact B&B Void Closure + Leaf Micro-Swap Polish
    if (Clock::now() < total_deadline && best_global.vol < upper_b) {
        auto vdl = std::min(total_deadline, Clock::now() + std::chrono::milliseconds(180));
        exact_void_closure(inst, best_global, vdl, 120000, tel);
        if (Clock::now() < total_deadline && best_global.vol < upper_b) {
            if (leaf_micro_swap_polish(inst, best_global, total_deadline, tel)) tel.leaf_polish_gains++;
        }
    }
}

// ============================================================================
// Certificate & Stats Writers
// ============================================================================

bool write_solution(const std::string& path, const Instance& inst, const Solution& sol,
                    double elapsed, const std::string& method_name) {
    std::ofstream out(path);
    if (!out) return false;
    double util = (100.0 * double(sol.vol)) / double(inst.container_vol);
    out << "MODE 3dclp_full_support\n";
    out << "METHOD " << method_name << "\n";
    out << "INSTANCE " << inst.inst_idx << "\n";
    out << "CONTAINER " << inst.L << " " << inst.W << " " << inst.H << "\n";
    out << "CONTAINER_VOL " << inst.container_vol << "\n";
    out << "PACKED_VOL " << sol.vol << "\n";
    out << "UTILIZATION " << std::fixed << std::setprecision(6) << util << "\n";
    out << "BOXES " << sol.boxes.size() << "\n";
    out << "TIME " << std::fixed << std::setprecision(3) << elapsed << "\n";
    for (const auto& p : sol.boxes) {
        out << "BOX " << p.type_id << " " << p.x << " " << p.y << " " << p.z << " "
            << p.dx << " " << p.dy << " " << p.dz << "\n";
    }
    return true;
}

bool write_stats_json(const std::string& path, const Instance& inst, const Telemetry& tel,
                      double total_wall, double cpu_sec, size_t n_boxes) {
    std::ofstream out(path);
    if (!out) return false;
    auto pct = [&](int64_t v) { return (100.0 * double(v)) / double(inst.container_vol); };
    out << std::fixed << std::setprecision(6);
    out << "{\n";
    out << "  \"instance\": " << inst.inst_idx << ",\n";
    out << "  \"container_vol\": " << inst.container_vol << ",\n";
    out << "  \"vol_wave0\": " << tel.vol_wave0 << ",\n";
    out << "  \"util_wave0_pct\": " << pct(tel.vol_wave0) << ",\n";
    out << "  \"vol_phase1\": " << tel.vol_phase1 << ",\n";
    out << "  \"util_phase1_pct\": " << pct(tel.vol_phase1) << ",\n";
    out << "  \"vol_after_init_bnb\": " << tel.vol_after_init_bnb << ",\n";
    out << "  \"util_after_init_bnb_pct\": " << pct(tel.vol_after_init_bnb) << ",\n";
    out << "  \"vol_final\": " << tel.vol_final << ",\n";
    out << "  \"util_final_pct\": " << pct(tel.vol_final) << ",\n";
    out << "  \"phase1_sec\": " << tel.phase1_sec << ",\n";
    out << "  \"phase2_sec\": " << std::max(0.0, total_wall - tel.phase1_sec) << ",\n";
    out << "  \"total_wall_sec\": " << total_wall << ",\n";
    out << "  \"cpu_sec\": " << cpu_sec << ",\n";
    out << "  \"boxes\": " << n_boxes << ",\n";
    out << "  \"max_bw\": " << tel.max_bw << ",\n";
    out << "  \"rollouts\": " << tel.rollouts << ",\n";
    out << "  \"bnb_nodes\": " << tel.bnb_nodes << ",\n";
    out << "  \"bnb_improvements\": " << tel.bnb_improvements << ",\n";
    out << "  \"lns_iters\": " << tel.lns_iters << ",\n";
    out << "  \"lns_improvements\": " << tel.lns_improvements << ",\n";
    out << "  \"plateau_accepts\": " << tel.plateau_accepts << ",\n";
    out << "  \"leaf_polish_gains\": " << tel.leaf_polish_gains << ",\n";
    out << "  \"operators\": [\n";
    for (size_t i = 0; i < tel.ops.size(); ++i) {
        const auto& op = tel.ops[i];
        out << "    {\"name\": \"" << op.name << "\", \"attempts\": " << op.attempts
            << ", \"accepted\": " << op.accepted
            << ", \"improvements\": " << op.improvements
            << ", \"total_gain_vol\": " << op.total_gain_vol
            << ", \"final_weight\": " << op.weight << "}"
            << (i + 1 < tel.ops.size() ? "," : "") << "\n";
    }
    out << "  ]\n";
    out << "}\n";
    return true;
}

} // namespace

int main(int argc, char** argv) {
    std::string inst_file;
    int inst_index = 1;
    std::string out_file;
    std::string stats_json_file;
    double time_limit = 28.0;
    double phase1_cap_high_k = 17.0; // ~61% for K > 5 -> guarantees >= 11s for Phase 2 LNS+B&B
    double phase1_cap_low_k  = 10.5; // ~37.5% for K <= 5 (immediate early handoff on beam exhaustion!)
    int max_blocks = 10000;
    int max_levels = 5;
    double min_fill = 0.98;
    uint64_t rng_seed = 42;

    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i];
        auto need = [&](const std::string& flag) -> std::string {
            if (i + 1 >= argc) { std::cerr << "Missing value for " << flag << "\n"; std::exit(2); }
            return argv[++i];
        };
        if (a == "--instance-file" || a == "-f") inst_file = need(a);
        else if (a == "--inst-index" || a == "-i") inst_index = std::stoi(need(a));
        else if (a == "--out" || a == "-o") out_file = need(a);
        else if (a == "--stats-json") stats_json_file = need(a);
        else if (a == "--time" || a == "-t") time_limit = std::stod(need(a));
        else if (a == "--phase1-cap") {
            double v = std::stod(need(a));
            phase1_cap_high_k = v;
            phase1_cap_low_k = std::min(phase1_cap_low_k, v);
        }
        else if (a == "--seed") rng_seed = std::stoull(need(a));
        else if (a == "--max-blocks") max_blocks = std::stoi(need(a));
        else if (a == "--max-levels") max_levels = std::stoi(need(a));
        else if (a == "--min-fill") min_fill = std::stod(need(a));
        else { std::cerr << "Unknown arg: " << a << "\n"; return 2; }
    }

    if (inst_file.empty()) {
        std::cerr << "Usage: clp_neon_ab --instance-file FILE --inst-index N [--out SOL] [--time SEC]\n";
        return 2;
    }

    Instance inst;
    std::string err;
    if (!load_br_instance(inst_file, inst_index, inst, err)) {
        std::cerr << "Load error: " << err << "\n";
        return 1;
    }

    TimePoint t0 = Clock::now();
    TimePoint total_deadline = t0 + std::chrono::milliseconds(static_cast<int64_t>(time_limit * 1000.0));
    const int64_t upper_bound = std::min(inst.container_vol, inst.total_item_vol);
    const int K = static_cast<int>(inst.items.size());

    std::vector<int> full_avail(K);
    for (int t = 0; t < K; ++t) full_avail[t] = inst.items[t].demand;

    // Phase 1 budget cap (scales proportionally with time_limit/28.0 when > 28s; identical to frozen at <= 28s)
    double p1_target = (K <= 5) ? phase1_cap_low_k : phase1_cap_high_k;
    if (time_limit < 28.0) p1_target = std::min(p1_target, time_limit * ((K <= 5) ? 0.38 : 0.61));
    else if (time_limit > 28.0) p1_target *= (time_limit / 28.0);
    double w0_target = p1_target * ((K <= 5) ? 0.52 : 0.59);

    // Build Pillar 1 primary Ceiling-Targeted FS-Deck GPB Block Library
    BlockLibrary lib_main = generate_fs_deck_blocks(inst, full_avail, min_fill, max_blocks, max_levels);

    SearchNode root;
    root.spaces.push_back({0, 0, 0, int16_t(inst.L), int16_t(inst.W), int16_t(inst.H)});
    root.rem = full_avail;

    Telemetry tel;
    Solution best_global;
    std::vector<Solution> elite_pool;
    std::vector<double> dual_w(K, 1.0);
    lib_main.update_dual_volumes(inst, dual_w);

    // ========================================================================
    // PHASE 1: Angle A Constructive Engine (Wave 0 + 3 Adaptive Dual Waves)
    //          Hands off IMMEDIATELY if beam exhausts early (e.g., BR1)!
    // ========================================================================
    {
        TimePoint dl0 = std::min(total_deadline,
                                 t0 + std::chrono::milliseconds(static_cast<int64_t>(w0_target * 1000.0)));
        EvalParams ep0;
        ep0.alpha_cs = 3.5;
        ep0.beta_loss = 1.0;
        ep0.gamma_nbox = 0.20;
        ep0.p_near = 0.04;
        ep0.flush_bonus = 0.22;
        ep0.dead_pen = 0.25;
        ep0.ceil_gap_pen = 0.10;
        ep0.deck_bonus = 0.10;
        ep0.scarcity_w = 0.18;
        ep0.space_rule = 0;
        ep0.exact_post_vloss = true;
        ep0.use_deck_shaping = true;
        ep0.use_dual = false;

        run_iterative_widening(inst, lib_main, root, ep0, 2048, 16, dl0, tel, best_global, &elite_pool);
        if (best_global.vol > 0 && best_global.vol < upper_bound) {
            exact_void_closure(inst, best_global,
                               std::min(total_deadline, Clock::now() + std::chrono::milliseconds(60)),
                               40000, tel);
        }
        tel.vol_wave0 = best_global.vol;
    }

    if (Clock::now() < total_deadline && best_global.vol < upper_bound) {
        TimePoint dl_p1 = std::min(total_deadline,
                                   t0 + std::chrono::milliseconds(static_cast<int64_t>(p1_target * 1000.0)));
        dual_w = inst.static_hardness;
        update_dual_shadow_prices(inst, elite_pool, dual_w, 0.45);

        const int n_waves = 3;
        for (int w = 0; w < n_waves && Clock::now() < dl_p1 && best_global.vol < upper_bound; ++w) {
            ++tel.dual_waves_run;
            auto now = Clock::now();
            auto rem_ms = std::chrono::duration_cast<std::chrono::milliseconds>(dl_p1 - now).count();
            if (rem_ms <= 80) break;
            TimePoint w_dl = (w == n_waves - 1) ? dl_p1 : (now + std::chrono::milliseconds(rem_ms / (n_waves - w)));

            EvalParams epw;
            epw.use_deck_shaping = true;
            epw.use_dual = true;
            epw.exact_post_vloss = true;
            epw.p_near = 0.04;

            if (w == 0) {
                // Wave 1: Dual-Priced FS-Deck-VCS + strong scarcity (Araya 4-corner on low-K, Manhattan on high-K)
                epw.alpha_cs = 3.5; epw.beta_loss = 1.0; epw.gamma_nbox = 0.20;
                epw.flush_bonus = 0.28; epw.dead_pen = 0.28; epw.ceil_gap_pen = 0.12; epw.deck_bonus = 0.12;
                epw.scarcity_w = 0.28;
                epw.space_rule = (K <= 5) ? 2 : 0;
                lib_main.update_dual_volumes(inst, dual_w);
                run_iterative_widening(inst, lib_main, root, epw, 1024, 16, w_dl, tel, best_global, &elite_pool);
            } else if (w == 1) {
                // Wave 2: Updated dual prices + Floor-Up Deck Consolidation + CS^4 + best_corner
                update_dual_shadow_prices(inst, elite_pool, dual_w, 0.50);
                epw.alpha_cs = 4.0; epw.beta_loss = 1.0; epw.gamma_nbox = 0.20;
                epw.flush_bonus = 0.32; epw.dead_pen = 0.30; epw.ceil_gap_pen = 0.14; epw.deck_bonus = 0.14;
                epw.scarcity_w = 0.22;
                epw.space_rule = 1;
                epw.try_best_corner = true;
                lib_main.update_dual_volumes(inst, dual_w);
                run_iterative_widening(inst, lib_main, root, epw, 1024, 16, w_dl, tel, best_global, &elite_pool);
            } else {
                // Wave 3: Updated dual prices + richer ceiling-tower & near-height GPB library
                update_dual_shadow_prices(inst, elite_pool, dual_w, 0.55);
                double f3 = (K >= 30) ? 0.968 : 0.975;
                bool near_xy = (K <= 5);
                BlockLibrary lib_rich = generate_fs_deck_blocks(inst, full_avail, f3,
                                                                std::min(max_blocks, 9500), max_levels,
                                                                -1, -1, -1, nullptr, near_xy, 0.88);
                lib_rich.update_dual_volumes(inst, dual_w);
                epw.alpha_cs = 4.0; epw.beta_loss = 1.0; epw.gamma_nbox = 0.20;
                epw.flush_bonus = 0.26; epw.dead_pen = 0.26; epw.ceil_gap_pen = 0.14; epw.deck_bonus = 0.12;
                epw.scarcity_w = 0.25;
                epw.space_rule = (K <= 5) ? 2 : 0;
                run_iterative_widening(inst, lib_rich, root, epw, 1024, 16, w_dl, tel, best_global, &elite_pool);
            }

            if (best_global.vol > 0 && best_global.vol < upper_bound) {
                exact_void_closure(inst, best_global,
                                   std::min(total_deadline, Clock::now() + std::chrono::milliseconds(60)),
                                   40000, tel);
            }
        }
    }
    tel.vol_phase1 = best_global.vol;
    tel.phase1_sec = elapsed_sec(t0);

    // ========================================================================
    // PHASE 2: Angle B Gravity-Consistent Box-Level ALNS + Angle A Exact B&B
    //          Gets ALL remaining budget up to total_deadline (12s to 22s!)
    // ========================================================================
    if (Clock::now() < total_deadline && best_global.vol < upper_bound && !best_global.boxes.empty()) {
        run_unified_lns_bnb(inst, best_global, elite_pool, dual_w, total_deadline, rng_seed, tel);
    }
    tel.vol_final = best_global.vol;

    int64_t final_chk = 0;
    std::string verr;
    if (!verify_packing_exact(inst, best_global.boxes, &final_chk, &verr) || final_chk != best_global.vol) {
        std::cerr << "INTERNAL VERIFY ERROR: " << verr << "\n";
        return 3;
    }

    double elapsed = elapsed_sec(t0);
    double cpu_sec = get_process_cpu_sec();
    double util = (100.0 * double(best_global.vol)) / double(inst.container_vol);
    double u_w0 = (100.0 * double(tel.vol_wave0)) / double(inst.container_vol);
    double u_p1 = (100.0 * double(tel.vol_phase1)) / double(inst.container_vol);

    std::cout << "INST=" << inst_index
              << " PACKED_VOL=" << best_global.vol
              << " CONTAINER_VOL=" << inst.container_vol
              << " UTIL=" << std::fixed << std::setprecision(4) << util << "%"
              << " W0=" << u_w0 << "%"
              << " P1=" << u_p1 << "%"
              << " DELTA_P2=" << std::showpos << (util - u_p1) << std::noshowpos
              << " P1_SEC=" << std::setprecision(2) << tel.phase1_sec << "s"
              << " LNS_ITERS=" << tel.lns_iters
              << " LNS_IMPR=" << tel.lns_improvements
              << " BNB_NODES=" << tel.bnb_nodes
              << " BOXES=" << best_global.boxes.size()
              << " BLOCKS=" << lib_main.meta.size()
              << " MAX_BW=" << tel.max_bw
              << " ROLLOUTS=" << tel.rollouts
              << " TIME=" << std::setprecision(3) << elapsed << "s"
              << " CPU=" << cpu_sec << "s\n";

    if (!out_file.empty()) {
        if (!write_solution(out_file, inst, best_global, elapsed, "neon_ab_unified_v1")) {
            std::cerr << "Failed to write solution to " << out_file << "\n";
            return 1;
        }
    }
    if (!stats_json_file.empty()) {
        write_stats_json(stats_json_file, inst, tel, elapsed, cpu_sec, best_global.boxes.size());
    }
    return 0;
}
