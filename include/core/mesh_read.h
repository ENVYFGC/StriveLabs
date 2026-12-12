#pragma once
#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

namespace mesh_read {

struct Bone {
    std::string name;
    int parent = -1;
    float pos[3]{};
    float rot[4]{};
    float scale[3]{};
};

struct Slot {
    std::string slot;
    std::string material;
};

struct Section {
    int slot = -1;
    std::string material;
    uint32_t first = 0;
    uint32_t tris = 0;
};

struct Weight {
    int16_t bone;
    int32_t vert;
    float w;
};

struct Mesh {
    std::string name;
    std::vector<Slot> slots;
    std::vector<Bone> bones;
    std::vector<float> pos;
    std::vector<float> nrm;
    std::vector<float> uv0;
    std::vector<uint32_t> idx;
    std::vector<Section> sections;
    std::vector<Weight> weights;
    size_t verts() const { return pos.size() / 3; }
};

bool read(const uint8_t* ua, size_t uaSize, const uint8_t* ue, size_t ueSize, Mesh& out, std::string& err);
bool exportName(const uint8_t* ua, size_t uaSize, std::string& out);

}
