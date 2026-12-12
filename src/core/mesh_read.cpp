#include "mesh_read.h"
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace mesh_read {
namespace {

struct Bad : std::runtime_error {
    using std::runtime_error::runtime_error;
};

void latin1(std::string& out, const uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        uint8_t c = p[i];
        if (c < 0x80) out += (char)c;
        else { out += (char)(0xC0 | (c >> 6)); out += (char)(0x80 | (c & 0x3F)); }
    }
}

void utf16(std::string& out, const uint8_t* p, size_t n) {
    for (size_t i = 0; i < n; ++i) {
        uint32_t c = p[2 * i] | (p[2 * i + 1] << 8);
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n) {
            uint32_t d = p[2 * i + 2] | (p[2 * i + 3] << 8);
            if (d >= 0xDC00 && d < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00); ++i; }
        }
        if (c < 0x80) out += (char)c;
        else if (c < 0x800) { out += (char)(0xC0 | (c >> 6)); out += (char)(0x80 | (c & 0x3F)); }
        else if (c < 0x10000) { out += (char)(0xE0 | (c >> 12)); out += (char)(0x80 | ((c >> 6) & 0x3F)); out += (char)(0x80 | (c & 0x3F)); }
        else { out += (char)(0xF0 | (c >> 18)); out += (char)(0x80 | ((c >> 12) & 0x3F)); out += (char)(0x80 | ((c >> 6) & 0x3F)); out += (char)(0x80 | (c & 0x3F)); }
    }
}

struct R {
    const uint8_t* d;
    size_t n;
    size_t o = 0;
    const std::vector<std::string>* names = nullptr;

    void need(size_t k) const {
        if (o > n || n - o < k) throw Bad("read past the end at " + std::to_string(o));
    }
    template <class T> T get() {
        need(sizeof(T));
        T v;
        std::memcpy(&v, d + o, sizeof(T));
        o += sizeof(T);
        return v;
    }
    uint8_t u8() { return get<uint8_t>(); }
    int16_t i16() { return get<int16_t>(); }
    int32_t i32() { return get<int32_t>(); }
    uint32_t u32() { return get<uint32_t>(); }
    int64_t i64() { return get<int64_t>(); }
    float f32() { return get<float>(); }
    bool b32() {
        uint32_t v = u32();
        if (v > 1) throw Bad("bool " + std::to_string(v) + " at " + std::to_string(o - 4));
        return v != 0;
    }
    void skip(size_t k) { need(k); o += k; }
    std::string fstr() {
        int32_t len = i32();
        std::string s;
        if (len == 0) return s;
        if (len < 0) {
            size_t c = (size_t)(-(int64_t)len);
            need(2 * c);
            utf16(s, d + o, c);
            o += 2 * c;
        } else {
            need((size_t)len);
            latin1(s, d + o, (size_t)len);
            o += (size_t)len;
        }
        while (!s.empty() && s.back() == 0) s.pop_back();
        return s;
    }
    std::string fname() {
        int32_t i = i32();
        int32_t num = i32();
        if (!names || i < 0 || (size_t)i >= names->size()) throw Bad("name index " + std::to_string(i) + " at " + std::to_string(o - 8));
        const std::string& s = (*names)[(size_t)i];
        return num == 0 ? s : s + "_" + std::to_string(num - 1);
    }
    int32_t count(size_t elem) {
        int32_t c = i32();
        if (c < 0) throw Bad("negative count at " + std::to_string(o - 4));
        need((size_t)c * elem);
        return c;
    }
    void skipArr(size_t elem) { int32_t c = count(elem); o += (size_t)c * elem; }
    const uint8_t* bulk(size_t elem, int32_t& c) {
        int32_t es = i32();
        c = i32();
        if (c < 0 || es < 0) throw Bad("bad bulk at " + std::to_string(o - 8));
        if (c && (size_t)es != elem) throw Bad("bulk element size " + std::to_string(es) + ", expected " + std::to_string(elem) + " at " + std::to_string(o - 8));
        need((size_t)c * elem);
        const uint8_t* p = d + o;
        o += (size_t)c * elem;
        return p;
    }
    void bulkRaw(int32_t& es, int32_t& c, const uint8_t*& p) {
        es = i32();
        c = i32();
        if (c < 0 || es < 0) throw Bad("bad bulk at " + std::to_string(o - 8));
        size_t k = (size_t)es * (size_t)c;
        need(k);
        p = d + o;
        o += k;
    }
    void strip(uint8_t& g, uint8_t& c) { g = u8(); c = u8(); }
};

struct Export {
    int32_t cls;
    std::string name;
    int64_t size;
    int64_t off;
};

struct Summary {
    int32_t header = 0;
    std::vector<std::string> names;
    std::vector<Export> exports;
    std::vector<std::string> imports;
};

void summary(const uint8_t* ua, size_t n, Summary& s) {
    R r{ua, n};
    if (r.u32() != 0x9E2A83C1u) throw Bad("not a package");
    int32_t legacy = r.i32();
    if (legacy != -4) r.i32();
    int32_t ue4 = r.i32();
    r.i32();
    if (ue4 == 0) ue4 = 518;
    int32_t cv = r.count(20);
    r.skip((size_t)cv * 20);
    s.header = r.i32();
    r.fstr();
    uint32_t flags = r.u32();
    int32_t nameCount = r.i32();
    int32_t nameOff = r.i32();
    if (ue4 >= 516 && !(flags & 0x80000000u)) r.fstr();
    r.i32(); r.i32();
    int32_t exportCount = r.i32();
    int32_t exportOff = r.i32();
    int32_t importCount = r.i32();
    int32_t importOff = r.i32();
    if (nameCount < 0 || exportCount < 0 || importCount < 0) throw Bad("bad summary counts");
    if ((size_t)nameCount > n / 8 || (size_t)exportCount > n / 100 || (size_t)importCount > n / 28) throw Bad("summary counts past the file");
    R rn{ua, n, (size_t)nameOff};
    s.names.reserve((size_t)nameCount);
    for (int32_t i = 0; i < nameCount; ++i) {
        s.names.push_back(rn.fstr());
        if (ue4 >= 504) rn.skip(4);
    }
    R re{ua, n, (size_t)exportOff, &s.names};
    for (int32_t i = 0; i < exportCount; ++i) {
        Export e;
        e.cls = re.i32(); re.i32(); re.i32(); re.i32();
        e.name = re.fname();
        re.u32();
        e.size = re.i64();
        e.off = re.i64();
        re.skip(60);
        s.exports.push_back(std::move(e));
    }
    R ri{ua, n, (size_t)importOff, &s.names};
    for (int32_t i = 0; i < importCount; ++i) {
        ri.fname(); ri.fname(); ri.i32();
        s.imports.push_back(ri.fname());
    }
}

std::string classOf(const Summary& s, const Export& e) {
    if (e.cls < 0 && (size_t)(-e.cls - 1) < s.imports.size()) return s.imports[(size_t)(-e.cls - 1)];
    if (e.cls > 0 && (size_t)(e.cls - 1) < s.exports.size()) return s.exports[(size_t)(e.cls - 1)].name;
    return "";
}

bool hasVertexColors(R& r) {
    bool colors = false;
    for (;;) {
        std::string name = r.fname();
        if (name == "None") return colors;
        std::string typ = r.fname();
        int32_t size = r.i32();
        r.i32();
        int extra = -1;
        if (typ == "StructProperty") { r.fname(); r.skip(16); }
        else if (typ == "BoolProperty") extra = r.u8();
        else if (typ == "ByteProperty" || typ == "EnumProperty") r.fname();
        else if (typ == "ArrayProperty" || typ == "SetProperty") r.fname();
        else if (typ == "MapProperty") { r.fname(); r.fname(); }
        if (r.u8()) r.skip(16);
        if (size < 0) throw Bad("negative property size");
        if (name == "bHasVertexColors") colors = extra == 1;
        r.skip((size_t)size);
    }
}

struct RawSection {
    int16_t mat;
    int32_t baseIndex;
    int32_t tris;
    uint32_t baseVertex;
    std::vector<uint16_t> boneMap;
    int32_t verts;
};

RawSection readSection(R& r) {
    uint8_t g, c;
    r.strip(g, c);
    RawSection s;
    s.mat = r.i16();
    s.baseIndex = r.i32();
    s.tris = r.i32();
    r.b32();
    r.b32();
    s.baseVertex = r.u32();
    int32_t cloth = r.count(64);
    r.skip((size_t)cloth * 64);
    int32_t nb = r.count(2);
    s.boneMap.resize((size_t)nb);
    if (nb) std::memcpy(s.boneMap.data(), r.d + r.o, (size_t)nb * 2);
    r.o += (size_t)nb * 2;
    s.verts = r.i32();
    r.i32();
    r.i16();
    r.skip(20);
    if (!(c & 1)) { r.skipArr(4); r.skipArr(8); }
    r.b32();
    return s;
}

void readIndices(R& r, std::vector<uint32_t>* out) {
    uint8_t size = r.u8();
    int32_t c;
    if (size == 2) {
        const uint8_t* p = r.bulk(2, c);
        if (out) { out->resize((size_t)c); for (int32_t i = 0; i < c; ++i) { uint16_t v; std::memcpy(&v, p + 2 * i, 2); (*out)[(size_t)i] = v; } }
    } else if (size == 4) {
        const uint8_t* p = r.bulk(4, c);
        if (out) { out->resize((size_t)c); std::memcpy(out->data(), p, (size_t)c * 4); }
    } else {
        throw Bad("index size " + std::to_string(size) + " at " + std::to_string(r.o - 1));
    }
}

float half(uint16_t h) {
    uint32_t s = (uint32_t)(h >> 15) << 31;
    uint32_t e = (h >> 10) & 0x1F;
    uint32_t m = h & 0x3FF;
    uint32_t bits;
    if (e == 0) {
        if (m == 0) bits = s;
        else {
            int k = -1;
            do { ++k; m <<= 1; } while (!(m & 0x400));
            bits = s | ((uint32_t)(127 - 15 - k) << 23) | ((m & 0x3FF) << 13);
        }
    } else if (e == 31) bits = s | 0x7F800000u | (m << 13);
    else bits = s | ((e + 127 - 15) << 23) | (m << 13);
    float f;
    std::memcpy(&f, &bits, 4);
    return f;
}

void readLod(R& r, bool hasColors, Mesh& m, const std::vector<RawSection>& secs) {
    uint8_t g, c;
    r.strip(g, c);
    readIndices(r, &m.idx);
    r.u32();
    uint32_t nv = r.u32();
    int32_t cnt;
    const uint8_t* pp = r.bulk(12, cnt);
    if ((uint32_t)cnt != nv) throw Bad("position count");
    m.pos.resize((size_t)nv * 3);
    if (nv) std::memcpy(m.pos.data(), pp, (size_t)nv * 12);
    uint8_t g1, c1;
    r.strip(g1, c1);
    uint32_t ntc = r.u32();
    uint32_t nv2 = r.u32();
    bool fullUv = r.b32();
    bool hpTangent = r.b32();
    if (nv2 != nv) throw Bad("tangent vertex count");
    if (hpTangent) throw Bad("high precision tangents are not handled");
    const uint8_t* tp = r.bulk(8, cnt);
    if ((uint32_t)cnt != nv) throw Bad("tangent count");
    m.nrm.resize((size_t)nv * 3);
    const float k127 = 127.5f;
    for (uint32_t v = 0; v < nv; ++v) {
        float f[3];
        for (int k = 0; k < 3; ++k) {
            int16_t b = (int8_t)tp[8 * v + 4 + k];
            f[k] = (float)(int16_t)(b + 128) / k127 - 1.0f;
        }
        float sq = 0.0f;
        sq = sq + f[0] * f[0];
        sq = sq + f[1] * f[1];
        sq = sq + f[2] * f[2];
        if (sq > 0.0f) {
            float s = 1.0f / std::sqrt(sq);
            for (int k = 0; k < 3; ++k) f[k] = f[k] * s;
        }
        for (int k = 0; k < 3; ++k) m.nrm[3 * v + k] = f[k];
    }
    size_t uvElem = fullUv ? 8 : 4;
    const uint8_t* up = r.bulk(uvElem, cnt);
    if ((uint64_t)cnt != (uint64_t)nv * ntc) throw Bad("uv count");
    m.uv0.resize((size_t)nv * 2);
    for (uint32_t v = 0; v < nv && ntc; ++v) {
        const uint8_t* q = up + ((size_t)v * ntc) * uvElem;
        if (fullUv) std::memcpy(&m.uv0[2 * v], q, 8);
        else {
            uint16_t a, b;
            std::memcpy(&a, q, 2);
            std::memcpy(&b, q + 2, 2);
            m.uv0[2 * v] = half(a);
            m.uv0[2 * v + 1] = half(b);
        }
    }
    uint8_t g2, c2;
    r.strip(g2, c2);
    r.b32();
    uint32_t maxInfl = r.u32();
    r.u32();
    uint32_t nv3 = r.u32();
    bool use16 = r.b32();
    if (nv3 != nv) throw Bad("skin vertex count");
    int32_t es, sn;
    const uint8_t* sp;
    r.bulkRaw(es, sn, sp);
    uint8_t g3, c3;
    r.strip(g3, c3);
    r.u32();
    int32_t es2, sn2;
    const uint8_t* sp2;
    r.bulkRaw(es2, sn2, sp2);
    if (hasColors) {
        uint8_t g4, c4;
        r.strip(g4, c4);
        r.u32();
        uint32_t cn = r.u32();
        if (cn) { int32_t cc; r.bulk(4, cc); }
    }
    if (!(c & 1)) readIndices(r, nullptr);

    size_t bsz = use16 ? 2 : 1;
    size_t per = maxInfl * bsz + maxInfl;
    if ((size_t)es * (size_t)sn != per * nv) throw Bad("skin buffer size");
    std::vector<int> owner(nv, -1);
    for (size_t si = 0; si < secs.size(); ++si) {
        const RawSection& s = secs[si];
        for (uint64_t v = s.baseVertex; v < (uint64_t)s.baseVertex + (uint64_t)(s.verts > 0 ? s.verts : 0) && v < nv; ++v) owner[(size_t)v] = (int)si;
    }
    const float w255 = (float)(1 / 255.0);
    for (uint32_t v = 0; v < nv; ++v) {
        const uint8_t* q = sp + (size_t)v * per;
        for (uint32_t k = 0; k < maxInfl; ++k) {
            uint8_t wb = q[maxInfl * bsz + k];
            if (!wb) continue;
            uint32_t bi;
            if (bsz == 2) { uint16_t t; std::memcpy(&t, q + 2 * k, 2); bi = t; }
            else bi = q[k];
            int16_t bone = 0;
            if (owner[v] >= 0) {
                const std::vector<uint16_t>& bm = secs[(size_t)owner[v]].boneMap;
                if (bm.empty()) throw Bad("section without a bone map");
                const uint16_t b = bm[bi < bm.size() ? bi : bm.size() - 1];
                if (b > 32767) throw Bad("bone map value past the bones");
                bone = (int16_t)b;
            }
            m.weights.push_back({bone, (int32_t)v, (float)wb * w255});
        }
    }
}

}

bool exportName(const uint8_t* ua, size_t uaSize, std::string& out) {
    try {
        Summary s;
        summary(ua, uaSize, s);
        for (const Export& e : s.exports)
            if (classOf(s, e) == "SkeletalMesh") { out = e.name; return true; }
    } catch (const std::exception&) {
    }
    return false;
}

bool read(const uint8_t* ua, size_t uaSize, const uint8_t* ue, size_t ueSize, Mesh& m, std::string& err) {
    try {
        Summary s;
        summary(ua, uaSize, s);
        const Export* ex = nullptr;
        for (const Export& e : s.exports) {
            if (classOf(s, e) != "SkeletalMesh") continue;
            if (ex) throw Bad("more than one skeletal mesh");
            ex = &e;
        }
        if (!ex) throw Bad("no skeletal mesh");
        if (ex->off < s.header) throw Bad("export offset before the header end");
        R r{ue, ueSize, (size_t)(ex->off - s.header), &s.names};
        m = Mesh{};
        m.name = ex->name;
        bool colors = hasVertexColors(r);
        if (r.b32()) r.skip(16);
        uint8_t g, c;
        r.strip(g, c);
        r.skip(28);
        int32_t nm = r.i32();
        if (nm < 0 || (size_t)nm > (ueSize - r.o) / 40) throw Bad("material count");
        for (int32_t i = 0; i < nm; ++i) {
            int32_t pidx = r.i32();
            Slot sl;
            sl.slot = r.fname();
            if (r.b32()) r.fname();
            r.skip(24);
            if (pidx < 0 && (size_t)(-pidx - 1) < s.imports.size()) sl.material = s.imports[(size_t)(-pidx - 1)];
            else if (pidx > 0 && (size_t)(pidx - 1) < s.exports.size()) sl.material = s.exports[(size_t)(pidx - 1)].name;
            else if (pidx == 0) sl.material = sl.slot;
            else throw Bad("material index " + std::to_string(pidx));
            m.slots.push_back(std::move(sl));
        }
        int32_t nb = r.i32();
        if (nb < 0 || (size_t)nb > (ueSize - r.o) / 12) throw Bad("bone count");
        m.bones.resize((size_t)nb);
        for (int32_t i = 0; i < nb; ++i) {
            m.bones[(size_t)i].name = r.fname();
            m.bones[(size_t)i].parent = r.i32();
        }
        if (r.i32() != nb) throw Bad("bone pose count");
        std::vector<float> wscale((size_t)nb * 3);
        for (int32_t i = 0; i < nb; ++i) {
            Bone& b = m.bones[(size_t)i];
            float pos[3];
            for (float& v : b.rot) v = r.f32();
            for (float& v : pos) v = r.f32();
            for (float& v : b.scale) v = r.f32();
            if (b.parent >= i) throw Bad("bone parent after the bone");
            for (int k = 0; k < 3; ++k) {
                float ps = b.parent >= 0 ? wscale[(size_t)b.parent * 3 + k] : 1.0f;
                wscale[(size_t)i * 3 + k] = ps * b.scale[k];
                b.pos[k] = pos[k] * ps;
            }
        }
        int32_t idxMap = r.i32();
        if (idxMap < 0) throw Bad("bone name map count");
        for (int32_t i = 0; i < idxMap; ++i) { r.fname(); r.i32(); }
        if (!r.b32()) throw Bad("not cooked");
        int32_t nlod = r.i32();
        if (nlod < 1) throw Bad("no LOD");
        r.strip(g, c);
        r.b32();
        bool inlined = r.b32();
        r.skipArr(2);
        int32_t ns = r.count(1);
        std::vector<RawSection> secs;
        for (int32_t i = 0; i < ns; ++i) secs.push_back(readSection(r));
        r.skipArr(2);
        r.u32();
        if (!inlined) throw Bad("LOD 0 not inlined");
        readLod(r, colors, m, secs);
        const size_t nv = m.verts();
        for (uint32_t v : m.idx)
            if (v >= nv) throw Bad("index past the vertices");
        for (const Weight& w : m.weights)
            if (w.bone < 0 || (size_t)w.bone >= m.bones.size()) throw Bad("weight on a bone the mesh hasn't");
        if (m.bones.size() > 65535) throw Bad("more than 65535 bones");
        if (m.slots.size() > 256) throw Bad("more than 256 material slots");
        for (const RawSection& sct : secs) {
            Section o;
            const bool has = sct.mat >= 0 && (size_t)sct.mat < m.slots.size();
            o.slot = has ? sct.mat : -1;
            o.material = has ? m.slots[(size_t)sct.mat].material : std::string();
            o.first = (uint32_t)sct.baseIndex;
            o.tris = (uint32_t)sct.tris;
            m.sections.push_back(std::move(o));
        }
        return true;
    } catch (const std::exception& e) {
        err = e.what();
        return false;
    }
}

}
