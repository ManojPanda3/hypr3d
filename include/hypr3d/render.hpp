#pragma once

#include "hypr3d/document.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace hypr3d::Render {

struct Options {
    int width = 512;
    int height = 512;
    std::string view = "iso";      // front back left right top bottom iso quad
    std::string mode = "shaded";   // shaded clay wire uv normals material_id section
    std::string background = "dark"; // dark|studio
    bool smooth = true;
    bool transparent = false;
    bool perspective = false;
    double fov = 35.0;
    char section_axis = 'x';       // x|y|z, clipping positive side
    double section_pos = 0.0;
    bool has_section_axis = false;
    std::string target;
    std::vector<std::string> objects;
};

struct Image {
    int width = 0;
    int height = 0;
    std::vector<uint8_t> rgba; // row-major, 4 channels
};

struct Result {
    bool ok = false;
    std::string error;
    Image image;
    std::vector<uint8_t> png;
    std::string view;
    std::string mode;
};

Result renderDocument(const Document& doc, const Options& options);
Result renderMesh(const MeshKernel::Mesh& mesh, const Options& options);
std::vector<uint8_t> encodePng(const Image& image);
bool decodePng(const std::vector<uint8_t>& bytes, Image& out, std::string& error);

}  // namespace hypr3d::Render
