// The files shapes are described in (shape_file.hpp), each read once and kept. The game hands over
// the bytes on the engine thread; a thread of its own makes sense of them, which takes some 10 ms
// for each megabyte.
//
// Engine thread.
#pragma once

#include <memory>
#include <string>

#include "shape_file.hpp"

namespace kcds::runtime::appearance::shape::files {

// Whether the file at `path` is known, which can also mean that it could not be used (named in the
// log). Begins to read one that is not, a few at a time.
bool ready(const std::string& path);

// The file once it is ready; null before, and for one that could not be used.
std::shared_ptr<const ShapeFile> at(const std::string& path);

// Forgets the files that no layer has and nobody asked for since the last time.
void free_idle();

// The world is left: another server can stream other files at the same paths.
void reset();

}  // namespace kcds::runtime::appearance::shape::files
