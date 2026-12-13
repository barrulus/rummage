#pragma once

#include <filesystem>
#include <string>

#include "rummage/core/worker_pool.hpp"

namespace rummage::platform {

struct MetadataCopyResult {
    std::filesystem::path path;
    std::string error;
};

// Worker-only: snapshot one regular file, run mat2 on the snapshot, then atomically
// publish a sibling without replacing anything. Never passes the original to mat2.
MetadataCopyResult create_metadata_copy(const std::filesystem::path& source,
                                        const std::filesystem::path& mat2,
                                        const core::CancelToken& token);

}  // namespace rummage::platform
