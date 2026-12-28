#pragma once

#include "hypr3d/document.hpp"

#include <string>
#include <vector>

namespace hypr3d::IO {

struct Options {
    bool triangulate = false;
    std::string units;       // mm|cm|m|in|ft; empty keeps document scale
    std::string target;      // optional single object filter
    bool yUp = true;         // convert Z-up geometry/sockets to glTF Y-up (gltf/glb)
    bool instance = true;    // share identical meshes between glTF nodes
};

struct Result {
    bool ok = false;
    std::string error;
    std::string format;
    std::string path;
    std::size_t bytes = 0;
};

bool save(const Document& doc, const std::string& path, const std::string& format,
          const Options& options, Result& out);
bool load(const std::string& path, Document& out, std::string& error);
std::string serialize(const Document& doc, const std::string& format, const Options& options,
                      std::string& error);
std::string formatFromPath(const std::string& path);
std::string extensionForFormat(const std::string& format);

}  // namespace hypr3d::IO
