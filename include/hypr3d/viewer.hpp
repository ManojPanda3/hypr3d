#pragma once

#include "hypr3d/document.hpp"

#include <string>

namespace hypr3d::Viewer {

/// Builds a self-contained interactive HTML viewer (no network dependencies)
/// for the evaluated geometry of a document.
std::string standaloneHtml(const Document& doc, const std::string& title, int previewSize = 512);

}  // namespace hypr3d::Viewer
