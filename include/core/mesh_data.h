#pragma once
#include <functional>
#include <string>
#include <vector>
#include "mesh_read.h"

namespace mesh_data {

constexpr int kAtlasGrid = 128;

void put16(std::string& out, const std::string& s);

std::string uvMesh(const mesh_read::Mesh& m, const std::string& name);
std::string atlasMesh(const mesh_read::Mesh& m);

using KindsOf = std::function<std::vector<std::string>(const std::string& slot)>;
bool pickMesh(const mesh_read::Mesh& m, const std::string& name, const KindsOf& kindsOf, std::string& out, std::string& err);

std::string uvFile(const std::vector<std::string>& meshes);
std::string atlasFile(const std::vector<std::string>& meshes);
std::string pickFile(const std::vector<std::string>& meshes);

enum class Kind { Uv, Atlas, Pick };
struct Entry {
    std::string name;
    std::string bytes;
};
bool entries(Kind k, const std::string& file, std::vector<Entry>& out);
std::vector<std::pair<std::string, std::string>> pickSlotKinds(const std::string& entry);
std::string merged(Kind k, const std::vector<Entry>& shipped, const std::vector<Entry>& own, const std::vector<std::string>& drop);

}
