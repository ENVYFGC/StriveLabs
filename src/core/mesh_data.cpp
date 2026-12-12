#include "mesh_data.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <map>
#include <utility>

namespace mesh_data {
namespace {

using mesh_read::Mesh;

template <class T> void put(std::string& out, T v) {
    char b[sizeof(T)];
    std::memcpy(b, &v, sizeof(T));
    out.append(b, sizeof(T));
}

struct V3 {
    double x, y, z;
};

struct Q4 {
    double x, y, z, w;
};

V3 cross(const V3& a, const V3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

Q4 qmul(const Q4& a, const Q4& b) {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y, a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w, a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

V3 qrot(const Q4& q, const V3& v) {
    V3 u{q.x, q.y, q.z};
    V3 c = cross(u, v);
    V3 t{c.x + q.w * v.x, c.y + q.w * v.y, c.z + q.w * v.z};
    V3 d = cross(u, t);
    return {v.x + 2 * d.x, v.y + 2 * d.y, v.z + 2 * d.z};
}

double norm(const V3& v) {
    return std::sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
}

void restPose(const Mesh& m, std::vector<Q4>& rot, std::vector<V3>& pos) {
    rot.clear();
    pos.clear();
    for (const mesh_read::Bone& b : m.bones) {
        Q4 r{b.rot[0], b.rot[1], b.rot[2], b.rot[3]};
        V3 p{b.pos[0], b.pos[1], b.pos[2]};
        if (b.parent < 0) {
            rot.push_back(r);
            pos.push_back(p);
        } else {
            const Q4 pr = rot[(size_t)b.parent];
            const V3 pp = pos[(size_t)b.parent];
            V3 o = qrot(pr, p);
            rot.push_back(qmul(pr, r));
            pos.push_back({pp.x + o.x, pp.y + o.y, pp.z + o.z});
        }
    }
}

std::vector<uint32_t> slotTris(const Mesh& m, const std::string& material, int slot = -2) {
    std::vector<uint32_t> tri;
    for (const mesh_read::Section& s : m.sections) {
        if (slot != -2 ? s.slot != slot : s.material != material) continue;
        size_t a = s.first, b = (size_t)s.first + (size_t)s.tris * 3;
        if (b > m.idx.size()) b = m.idx.size();
        if (a < b) tri.insert(tri.end(), m.idx.begin() + (ptrdiff_t)a, m.idx.begin() + (ptrdiff_t)b);
    }
    tri.resize(tri.size() / 3 * 3);
    return tri;
}

std::vector<uint32_t> weightStarts(const Mesh& m) {
    size_t nv = m.verts();
    std::vector<uint32_t> starts(nv + 1, 0);
    for (const mesh_read::Weight& w : m.weights)
        if ((size_t)w.vert < nv) ++starts[(size_t)w.vert + 1];
    for (size_t i = 0; i < nv; ++i) starts[i + 1] += starts[i];
    return starts;
}

double pairwise(const double* a, size_t n) {
    if (n < 8) {
        double r = -0.0;
        for (size_t i = 0; i < n; ++i) r += a[i];
        return r;
    }
    if (n <= 128) {
        double r[8];
        for (int j = 0; j < 8; ++j) r[j] = a[j];
        size_t i = 8;
        for (; i < n - (n % 8); i += 8)
            for (int j = 0; j < 8; ++j) r[j] += a[i + (size_t)j];
        double res = ((r[0] + r[1]) + (r[2] + r[3])) + ((r[4] + r[5]) + (r[6] + r[7]));
        for (; i < n; ++i) res += a[i];
        return res;
    }
    size_t n2 = n / 2;
    n2 -= n2 % 8;
    return pairwise(a, n2) + pairwise(a + n2, n - n2);
}

}

void put16(std::string& out, const std::string& s) {
    put<uint16_t>(out, (uint16_t)s.size());
    out += s;
}

std::string uvMesh(const Mesh& m, const std::string& name) {
    std::vector<std::string> order;
    std::map<std::string, std::string> tris;
    const float* P = m.pos.data();
    if (!m.uv0.empty()) {
        for (const mesh_read::Section& s : m.sections) {
            if (std::find(order.begin(), order.end(), s.material) == order.end()) order.push_back(s.material);
            std::string& out = tris[s.material];
            size_t end = std::min(m.idx.size(), (size_t)s.first + (size_t)s.tris * 3);
            for (size_t i = s.first; i + 3 <= end; i += 3) {
                uint32_t t[3] = {m.idx[i], m.idx[i + 1], m.idx[i + 2]};
                auto same = [&](uint32_t a, uint32_t b) {
                    return P[3 * a] == P[3 * b] && P[3 * a + 1] == P[3 * b + 1] && P[3 * a + 2] == P[3 * b + 2];
                };
                if (same(t[0], t[1]) || same(t[1], t[2]) || same(t[0], t[2])) continue;
                for (uint32_t v : t) {
                    put<float>(out, m.uv0[2 * v]);
                    put<float>(out, m.uv0[2 * v + 1]);
                }
            }
        }
    }
    std::string out;
    put16(out, name);
    put<uint32_t>(out, (uint32_t)order.size());
    for (size_t k = 0; k < order.size(); ++k) {
        const std::string& mat = order[k];
        int32_t idx = -1;
        for (size_t j = 0; j < m.slots.size(); ++j)
            if (m.slots[j].slot == mat) { idx = (int32_t)j; break; }
        if (idx < 0)
            for (const mesh_read::Section& s : m.sections)
                if (s.material == mat && s.slot >= 0) { idx = s.slot; break; }
        if (idx < 0) idx = (int32_t)k;
        const std::string& t = tris[mat];
        put16(out, mat);
        put<int32_t>(out, idx);
        put<uint32_t>(out, (uint32_t)(t.size() / 24));
        out += t;
    }
    return out;
}

std::string atlasMesh(const Mesh& m) {
    const int G = kAtlasGrid;
    const float Gf = (float)G;
    std::vector<Q4> rot;
    std::vector<V3> pos;
    restPose(m, rot, pos);
    std::vector<uint32_t> starts = weightStarts(m);
    const float* UV = m.uv0.data();
    const float* P = m.pos.data();
    const float* N = m.nrm.data();

    std::string out;
    put16(out, m.name);
    put<uint16_t>(out, (uint16_t)m.bones.size());
    for (size_t i = 0; i < m.bones.size(); ++i) {
        put16(out, m.bones[i].name);
        put<int16_t>(out, (int16_t)m.bones[i].parent);
        put<float>(out, (float)pos[i].x); put<float>(out, (float)pos[i].y); put<float>(out, (float)pos[i].z);
        put<float>(out, (float)rot[i].x); put<float>(out, (float)rot[i].y); put<float>(out, (float)rot[i].z); put<float>(out, (float)rot[i].w);
    }
    put<uint32_t>(out, (uint32_t)m.slots.size());

    struct Sample {
        uint16_t bone;
        V3 lp, ln, p;
    };
    for (size_t si = 0; si < m.slots.size(); ++si) {
        const std::string& name = m.slots[si].slot;
        std::string low = name;
        for (char& ch : low) if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
        put16(out, name);
        if (low.find("shadow") != std::string::npos || low.find("outline") != std::string::npos || low.find("decal") != std::string::npos || m.uv0.empty()) {
            put<uint32_t>(out, 0);
            continue;
        }
        std::vector<uint32_t> tri = slotTris(m, name, (int)si);
        std::map<std::pair<int, int>, std::vector<Sample>> cells;
        std::vector<std::pair<int, int>> pts;
        std::vector<std::pair<int16_t, double>> acc;
        for (size_t ti = 0; ti + 3 <= tri.size(); ti += 3) {
            const uint32_t t[3] = {tri[ti], tri[ti + 1], tri[ti + 2]};
            float u[3][2];
            bool finite = true;
            for (int k = 0; k < 3; ++k)
                for (int d = 0; d < 2; ++d) {
                    u[k][d] = UV[2 * t[k] + d] * Gf;
                    if (!std::isfinite(u[k][d])) finite = false;
                }
            if (!finite) continue;
            float mn[2], mx[2];
            for (int d = 0; d < 2; ++d) {
                mn[d] = std::min(std::min(u[0][d], u[1][d]), u[2][d]);
                mx[d] = std::max(std::max(u[0][d], u[1][d]), u[2][d]);
            }
            float sh[2] = {std::floor(mn[0] / Gf), std::floor(mn[1] / Gf)};
            if (std::floor(mx[0] / Gf) == sh[0] && std::floor(mx[1] / Gf) == sh[1]) {
                for (int k = 0; k < 3; ++k)
                    for (int d = 0; d < 2; ++d) u[k][d] = u[k][d] - sh[d] * Gf;
                for (int d = 0; d < 2; ++d) {
                    mn[d] = std::min(std::min(u[0][d], u[1][d]), u[2][d]);
                    mx[d] = std::max(std::max(u[0][d], u[1][d]), u[2][d]);
                }
            }
            int x0 = (int)std::floor(mn[0]), y0 = (int)std::floor(mn[1]);
            int x1 = (int)std::ceil(mx[0]), y1 = (int)std::ceil(mx[1]);
            int corner[3][2];
            pts.clear();
            for (int k = 0; k < 3; ++k) {
                corner[k][0] = (int)std::floor(u[k][0]);
                corner[k][1] = (int)std::floor(u[k][1]);
                pts.push_back({corner[k][0], corner[k][1]});
            }
            for (int cy = std::max(0, y0); cy <= std::min(G - 1, y1); ++cy)
                for (int cx = std::max(0, x0); cx <= std::min(G - 1, x1); ++cx) pts.push_back({cx, cy});
            const float a[2] = {u[1][0] - u[0][0], u[1][1] - u[0][1]};
            const float b[2] = {u[2][0] - u[0][0], u[2][1] - u[0][1]};
            const float den = a[0] * b[1] - a[1] * b[0];
            for (const auto& pt : pts) {
                const int cx = pt.first, cy = pt.second;
                if (!(0 <= cx && cx < G && 0 <= cy && cy < G)) continue;
                double bary[3];
                if (den != 0) {
                    const double c0 = (cx + .5) - (double)u[0][0];
                    const double c1 = (cy + .5) - (double)u[0][1];
                    const double l1 = (c0 * (double)b[1] - c1 * (double)b[0]) / (double)den;
                    const double l2 = ((double)a[0] * c1 - (double)a[1] * c0) / (double)den;
                    const double l0 = 1 - l1 - l2;
                    const bool inside = std::min(std::min(l0, l1), l2) >= -1e-4;
                    if (!inside) {
                        bool isCorner = false;
                        for (int k = 0; k < 3; ++k)
                            if (corner[k][0] == cx && corner[k][1] == cy) isCorner = true;
                        if (!isCorner) continue;
                    }
                    double l[3] = {l0, l1, l2};
                    for (double& v : l) v = std::min(std::max(v, 0.0), 1.0);
                    const double s = l[0] + l[1] + l[2];
                    if (s > 0) for (int k = 0; k < 3; ++k) bary[k] = l[k] / s;
                    else for (double& v : bary) v = 1.0 / 3;
                } else {
                    for (double& v : bary) v = 1.0 / 3;
                }
                V3 p{0, 0, 0}, n{0, 0, 0};
                for (int k = 0; k < 3; ++k) {
                    const float* pk = P + 3 * t[k];
                    const float* nk = N + 3 * t[k];
                    p.x = p.x + (double)pk[0] * bary[k]; p.y = p.y + (double)pk[1] * bary[k]; p.z = p.z + (double)pk[2] * bary[k];
                    n.x = n.x + (double)nk[0] * bary[k]; n.y = n.y + (double)nk[1] * bary[k]; n.z = n.z + (double)nk[2] * bary[k];
                }
                const double nl = std::max(norm(n), 1e-6);
                n = {n.x / nl, n.y / nl, n.z / nl};
                acc.clear();
                for (int k = 0; k < 3; ++k) {
                    const uint32_t v = t[k];
                    for (uint32_t j = starts[v]; j < starts[v + 1]; ++j) {
                        const mesh_read::Weight& w = m.weights[j];
                        const double add = (double)w.w * bary[k];
                        bool found = false;
                        for (auto& e : acc)
                            if (e.first == w.bone) { e.second = e.second + add; found = true; break; }
                        if (!found) acc.push_back({w.bone, 0 + add});
                    }
                }
                if (acc.empty()) continue;
                size_t best = 0;
                for (size_t e = 1; e < acc.size(); ++e)
                    if (acc[e].second > acc[best].second) best = e;
                const int bone = acc[best].first;
                std::vector<Sample>& lst = cells[{cx, cy}];
                if (lst.size() >= 4) continue;
                bool near = false;
                for (const Sample& q : lst)
                    if (norm({q.p.x - p.x, q.p.y - p.y, q.p.z - p.z}) < 8.0) { near = true; break; }
                if (near) continue;
                const Q4 r = rot[(size_t)bone];
                const Q4 inv{-r.x, -r.y, -r.z, r.w};
                const V3 pb = pos[(size_t)bone];
                Sample smp;
                smp.bone = (uint16_t)bone;
                smp.lp = qrot(inv, {p.x - pb.x, p.y - pb.y, p.z - pb.z});
                smp.ln = qrot(inv, n);
                smp.p = p;
                lst.push_back(smp);
            }
        }
        uint32_t count = 0;
        for (const auto& c : cells) count += (uint32_t)c.second.size();
        put<uint32_t>(out, count);
        for (const auto& c : cells) {
            for (const Sample& s : c.second) {
                put<uint16_t>(out, (uint16_t)c.first.first);
                put<uint16_t>(out, (uint16_t)c.first.second);
                put<uint16_t>(out, s.bone);
                const double lq[3] = {s.lp.x, s.lp.y, s.lp.z};
                const double ln[3] = {s.ln.x, s.ln.y, s.ln.z};
                for (double v : lq) put<int16_t>(out, (int16_t)std::min(std::max(std::nearbyint(v * 10), -32767.0), 32767.0));
                for (double v : ln) put<int8_t>(out, (int8_t)std::min(std::max(std::nearbyint(v * 127), -127.0), 127.0));
            }
        }
    }
    return out;
}

bool pickMesh(const Mesh& m, const std::string& name, const KindsOf& kindsOf, std::string& out, std::string& err) {
    std::vector<Q4> rot;
    std::vector<V3> pos;
    restPose(m, rot, pos);
    std::vector<uint32_t> starts = weightStarts(m);
    const size_t nv = m.verts();
    std::vector<std::string> seen;
    for (const mesh_read::Section& s : m.sections)
        if (std::find(seen.begin(), seen.end(), s.material) == seen.end()) seen.push_back(s.material);

    std::vector<std::string> slots, extra;
    std::vector<std::pair<uint16_t, double>> ws;
    for (const std::string& sn : seen) {
        std::vector<std::string> kinds = kindsOf(sn);
        if (kinds.empty()) continue;
        std::vector<uint32_t> tri = slotTris(m, sn);
        if (m.uv0.empty()) continue;
        std::vector<uint32_t> used(tri);
        std::sort(used.begin(), used.end());
        used.erase(std::unique(used.begin(), used.end()), used.end());
        for (uint32_t v : used)
            if (v >= nv) { err = "index past the vertices"; return false; }
        std::vector<uint32_t> remap(nv, 0);
        for (size_t i = 0; i < used.size(); ++i) remap[used[i]] = (uint32_t)i;
        const size_t nu = used.size();
        std::vector<double> p(nu * 3), uv(nu * 2);
        for (size_t i = 0; i < nu; ++i) {
            const uint32_t v = used[i];
            bool ok = true;
            for (int d = 0; d < 3; ++d) { p[3 * i + d] = m.pos[3 * v + d]; ok = ok && std::isfinite(p[3 * i + d]); }
            for (int d = 0; d < 2; ++d) { uv[2 * i + d] = m.uv0[2 * v + d]; ok = ok && std::isfinite(uv[2 * i + d]); }
            if (!ok) {
                for (int d = 0; d < 3; ++d) p[3 * i + d] = 0;
                for (int d = 0; d < 2; ++d) uv[2 * i + d] = 0;
            }
        }
        double plo[3], pspan[3], lo[2], span[2];
        for (int d = 0; d < 3; ++d) {
            double a = INFINITY, b = -INFINITY;
            for (size_t i = 0; i < nu; ++i) { a = std::min(a, p[3 * i + d]); b = std::max(b, p[3 * i + d]); }
            plo[d] = a;
            pspan[d] = std::max(b - a, 1e-4);
        }
        for (int d = 0; d < 2; ++d) {
            double a = INFINITY, b = -INFINITY;
            for (size_t i = 0; i < nu; ++i) { a = std::min(a, uv[2 * i + d]); b = std::max(b, uv[2 * i + d]); }
            lo[d] = a;
            span[d] = std::max(b - a, 1e-6);
        }
        std::string vb, ib;
        uint32_t nib = 0;
        std::vector<double> wv;
        for (size_t i = 0; i < nu; ++i) {
            const uint32_t v = used[i];
            for (int d = 0; d < 3; ++d) {
                double q = std::nearbyint((p[3 * i + d] - plo[d]) / pspan[d] * 65535);
                q = std::min(std::max(q, 0.0), 65535.0);
                put<int16_t>(vb, (int16_t)(q - 32768));
            }
            for (int d = 0; d < 2; ++d) {
                double q = std::nearbyint((uv[2 * i + d] - lo[d]) / span[d] * 65535);
                q = std::min(std::max(q, 0.0), 65535.0);
                put<uint16_t>(vb, (uint16_t)q);
            }
            ws.clear();
            for (uint32_t j = starts[v]; j < starts[v + 1]; ++j) ws.push_back({(uint16_t)m.weights[j].bone, (double)m.weights[j].w});
            std::stable_sort(ws.begin(), ws.end(), [](const auto& a, const auto& b) { return a.second > b.second; });
            if (ws.size() > 255) { err = "more than 255 bones on a vertex in " + name; return false; }
            const size_t cnt = ws.size();
            put<uint8_t>(vb, (uint8_t)std::max<size_t>(cnt, 1));
            put<uint8_t>(vb, 0);
            if (!cnt) {
                put<uint16_t>(ib, 0);
                put<uint16_t>(ib, 65535);
                ++nib;
                continue;
            }
            wv.clear();
            for (const auto& e : ws) wv.push_back(e.second);
            double tot = wv[0] + pairwise(wv.data() + 1, cnt - 1);
            if (!(tot > 0)) tot = 1;
            for (const auto& e : ws) {
                double q = std::nearbyint(e.second / tot * 65535);
                q = std::min(std::max(q, 0.0), 65535.0);
                put<uint16_t>(ib, e.first);
                put<uint16_t>(ib, (uint16_t)q);
                ++nib;
            }
        }
        const bool wide = nu > 65535;
        std::string tb;
        for (uint32_t v : tri) {
            if (wide) put<uint32_t>(tb, remap[v]);
            else put<uint16_t>(tb, (uint16_t)remap[v]);
        }
        std::string body;
        put<float>(body, (float)lo[0]); put<float>(body, (float)lo[1]); put<float>(body, (float)span[0]); put<float>(body, (float)span[1]);
        for (int d = 0; d < 3; ++d) put<float>(body, (float)plo[d]);
        for (int d = 0; d < 3; ++d) put<float>(body, (float)pspan[d]);
        put<uint32_t>(body, (uint32_t)nu);
        put<uint32_t>(body, (uint32_t)(tri.size() / 3));
        put<uint8_t>(body, wide ? 1 : 0);
        put<uint32_t>(body, nib);
        body += vb;
        body += ib;
        body += tb;
        std::string s;
        put16(s, sn);
        put16(s, kinds[0]);
        slots.push_back(s + body);
        for (size_t k = 1; k < kinds.size(); ++k) {
            std::string e;
            put16(e, sn);
            put16(e, kinds[k]);
            extra.push_back(e + body);
        }
    }
    for (std::string& e : extra) slots.push_back(std::move(e));
    if (slots.empty()) return false;
    out.clear();
    put16(out, name);
    put<uint16_t>(out, (uint16_t)m.bones.size());
    for (size_t i = 0; i < m.bones.size(); ++i) {
        put16(out, m.bones[i].name);
        put<float>(out, (float)pos[i].x); put<float>(out, (float)pos[i].y); put<float>(out, (float)pos[i].z);
        put<float>(out, (float)rot[i].x); put<float>(out, (float)rot[i].y); put<float>(out, (float)rot[i].z); put<float>(out, (float)rot[i].w);
    }
    put<uint32_t>(out, (uint32_t)slots.size());
    for (const std::string& s : slots) out += s;
    return true;
}

std::string uvFile(const std::vector<std::string>& meshes) {
    std::string out = "SLUV";
    put<uint32_t>(out, 1);
    put<uint32_t>(out, (uint32_t)meshes.size());
    for (const std::string& m : meshes) out += m;
    return out;
}

std::string atlasFile(const std::vector<std::string>& meshes) {
    std::string out = "SLAT";
    put<uint32_t>(out, 2);
    put<uint32_t>(out, (uint32_t)kAtlasGrid);
    put<uint32_t>(out, (uint32_t)meshes.size());
    for (const std::string& m : meshes) out += m;
    return out;
}

std::string pickFile(const std::vector<std::string>& meshes) {
    std::string out = "SLPK";
    put<uint32_t>(out, 2);
    put<uint32_t>(out, (uint32_t)meshes.size());
    for (const std::string& m : meshes) out += m;
    return out;
}

namespace {

struct Cur {
    const std::string& b;
    size_t o;
    bool ok = true;
    bool take(void* d, size_t n) {
        if (!ok || n > b.size() - o) return ok = false;
        std::memcpy(d, b.data() + o, n);
        o += n;
        return true;
    }
    bool skip(uint64_t n) {
        if (!ok || n > b.size() - o) return ok = false;
        o += (size_t)n;
        return true;
    }
    template <class T> T get() {
        T v{};
        take(&v, sizeof(T));
        return v;
    }
    std::string s16() {
        uint16_t n = get<uint16_t>();
        if (!ok || n > b.size() - o) { ok = false; return {}; }
        std::string r = b.substr(o, n);
        o += n;
        return r;
    }
};

std::string lower(std::string s) {
    for (char& c : s) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

bool pickSlot(Cur& c, std::string* slot, std::string* kind) {
    std::string sn = c.s16();
    std::string k = c.s16();
    c.skip(40);
    uint32_t nv = c.get<uint32_t>(), nt = c.get<uint32_t>();
    uint8_t wide = c.get<uint8_t>();
    uint32_t ni = c.get<uint32_t>();
    c.skip((uint64_t)nv * 12 + (uint64_t)ni * 4 + (uint64_t)nt * 3 * (wide ? 4 : 2));
    if (slot) *slot = sn;
    if (kind) *kind = k;
    return c.ok;
}

}

bool entries(Kind k, const std::string& b, std::vector<Entry>& out) {
    out.clear();
    if (b.size() < 12) return false;
    const char* magic = k == Kind::Uv ? "SLUV" : k == Kind::Atlas ? "SLAT" : "SLPK";
    if (b.compare(0, 4, magic) != 0) return false;
    Cur c{b, 4};
    uint32_t ver = c.get<uint32_t>();
    if (k == Kind::Uv && ver != 1) return false;
    if (k == Kind::Atlas && (ver != 2 || c.get<uint32_t>() != (uint32_t)kAtlasGrid)) return false;
    if (k == Kind::Pick && ver != 2) return false;
    uint32_t n = c.get<uint32_t>();
    if (!c.ok || n > 4096) return false;
    for (uint32_t i = 0; i < n && c.ok; ++i) {
        size_t s = c.o;
        Entry e;
        e.name = c.s16();
        if (k == Kind::Uv) {
            uint32_t ns = c.get<uint32_t>();
            for (uint32_t j = 0; j < ns && c.ok; ++j) { c.s16(); c.get<int32_t>(); uint32_t t = c.get<uint32_t>(); c.skip((uint64_t)t * 24); }
        } else {
            uint16_t nb = c.get<uint16_t>();
            for (uint16_t j = 0; j < nb && c.ok; ++j) { c.s16(); c.skip(k == Kind::Atlas ? 30 : 28); }
            uint32_t ns = c.get<uint32_t>();
            for (uint32_t j = 0; j < ns && c.ok; ++j) {
                if (k == Kind::Atlas) { c.s16(); uint32_t t = c.get<uint32_t>(); c.skip((uint64_t)t * 15); }
                else pickSlot(c, nullptr, nullptr);
            }
        }
        if (!c.ok) break;
        e.bytes = b.substr(s, c.o - s);
        out.push_back(std::move(e));
    }
    if (!c.ok || c.o != b.size()) { out.clear(); return false; }
    return true;
}

std::vector<std::pair<std::string, std::string>> pickSlotKinds(const std::string& entry) {
    std::vector<std::pair<std::string, std::string>> out;
    Cur c{entry, 0};
    c.s16();
    uint16_t nb = c.get<uint16_t>();
    for (uint16_t j = 0; j < nb && c.ok; ++j) { c.s16(); c.skip(28); }
    uint32_t ns = c.get<uint32_t>();
    for (uint32_t j = 0; j < ns && c.ok; ++j) {
        std::string s, k;
        if (pickSlot(c, &s, &k)) out.push_back({s, k});
    }
    return out;
}

std::string merged(Kind k, const std::vector<Entry>& shipped, const std::vector<Entry>& own, const std::vector<std::string>& drop) {
    std::vector<std::string> out;
    std::vector<bool> used(own.size(), false);
    for (const Entry& e : shipped) {
        const std::string ln = lower(e.name);
        bool done = false;
        for (size_t i = 0; i < own.size(); ++i)
            if (!used[i] && lower(own[i].name) == ln) { out.push_back(own[i].bytes); used[i] = true; done = true; break; }
        if (done) continue;
        if (std::find(drop.begin(), drop.end(), ln) != drop.end()) continue;
        out.push_back(e.bytes);
    }
    for (size_t i = 0; i < own.size(); ++i)
        if (!used[i]) out.push_back(own[i].bytes);
    return k == Kind::Uv ? uvFile(out) : k == Kind::Atlas ? atlasFile(out) : pickFile(out);
}

}
