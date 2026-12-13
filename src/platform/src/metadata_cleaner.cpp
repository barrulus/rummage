#include "rummage/platform/metadata_cleaner.hpp"

#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

#include "rummage/core/i18n.hpp"
#include "rummage/platform/extensions.hpp"

namespace rummage::platform {
namespace {
struct Fd {
    int value{-1};

    ~Fd() {
        if (value >= 0)
            close(value);
    }
};

struct Staging {
    std::filesystem::path path;

    ~Staging() {
        std::error_code ignored;
        if (!path.empty())
            std::filesystem::remove_all(path, ignored);
    }
};

// Match mat2's splitext naming, including compound tar extensions and dotfiles.
std::pair<std::string, std::string> split_name(const std::filesystem::path& path) {
    const auto name = path.filename().string();
    auto dot = name.rfind('.');
    if (dot == std::string::npos || name.find_first_not_of('.') >= dot)
        return {name, {}};
    if (dot > 4 && name.substr(dot - 4, 4) == ".tar")
        dot -= 4;
    return {name.substr(0, dot), name.substr(dot)};
}

MetadataCopyResult failed(std::string message) { return {{}, std::move(message)}; }

MetadataCopyResult io_error() {
    return failed(i18n::trf("Could not create the cleaned copy: {}",
                            std::error_code{errno, std::generic_category()}.message()));
}
}  // namespace

MetadataCopyResult create_metadata_copy(const std::filesystem::path& source,
                                        const std::filesystem::path& mat2,
                                        const core::CancelToken& token) {
    if (!source.is_absolute() || source.native().find('\0') != std::string::npos)
        return failed(std::string{i18n::tr("Choose a local file to clean")});
    if (token.cancelled())
        return failed(std::string{i18n::tr("Metadata cleaning cancelled")});
    Fd parent{open(source.parent_path().c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)};
    if (parent.value < 0)
        return io_error();
    Fd input{openat(parent.value, source.filename().c_str(),
                    O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC)};
    if (input.value < 0) {
        if (errno == ELOOP)
            return failed(std::string{i18n::tr("Open the link's target folder to clean the file")});
        return io_error();
    }
    struct stat before{};
    if (fstat(input.value, &before) != 0)
        return io_error();
    if (!S_ISREG(before.st_mode))
        return failed(std::string{i18n::tr("Metadata cleaning requires one regular file")});

    // Keep staging on the destination filesystem so publication is an atomic rename.
    auto pattern = (source.parent_path() / ".rummage-clean-XXXXXX").string();
    if (!mkdtemp(pattern.data()))
        return io_error();
    Staging staging{pattern};
    const auto [stem, extension] = split_name(source);
    const auto snapshot = staging.path / ("input" + extension);
    const auto output = staging.path / ("input.cleaned" + extension);
    Fd copy{open(snapshot.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600)};
    if (copy.value < 0)
        return io_error();
    std::array<char, 128 * 1024> bytes{};
    off_t remaining = before.st_size;
    while (remaining > 0) {
        if (token.cancelled())
            return failed(std::string{i18n::tr("Metadata cleaning cancelled")});
        const auto count =
            read(input.value, bytes.data(),
                 static_cast<std::size_t>(std::min(remaining, static_cast<off_t>(bytes.size()))));
        if (count < 0 && errno == EINTR)
            continue;
        if (count < 0)
            return io_error();
        if (count == 0)
            return failed(std::string{i18n::tr("The file changed while it was being copied")});
        ssize_t offset = 0;
        while (offset < count) {
            const auto written =
                write(copy.value, bytes.data() + offset, static_cast<std::size_t>(count - offset));
            if (written < 0 && errno == EINTR)
                continue;
            if (written <= 0)
                return io_error();
            offset += written;
        }
        remaining -= count;
    }
    struct stat after{};
    if (fstat(input.value, &after) != 0 || fsync(copy.value) != 0)
        return io_error();
    if (before.st_size != after.st_size || before.st_mtim.tv_sec != after.st_mtim.tv_sec ||
        before.st_mtim.tv_nsec != after.st_mtim.tv_nsec ||
        before.st_ctim.tv_sec != after.st_ctim.tv_sec ||
        before.st_ctim.tv_nsec != after.st_ctim.tv_nsec)
        return failed(std::string{i18n::tr("The file changed while it was being copied")});

    // Reuse the bounded subprocess runner: literal argv, process-group cancellation,
    // no inherited descriptors, and a generous deadline for documents and video.
    const auto result =
        extensions::run({mat2.string(), "--unknown-members", "abort", "--", snapshot.string()},
                        staging.path, {}, token, std::chrono::minutes{30}, 64 * 1024);
    if (token.cancelled())
        return failed(std::string{i18n::tr("Metadata cleaning cancelled")});
    if (!result.error.empty() || result.code != 0)
        return failed(std::string{i18n::tr(
                          "mat2 could not clean this file. The format may be unsupported, a "
                          "dependency may be missing, or processing may have failed. No copy "
                          "was published.")} +
                      (result.output.empty() ? "" : "\n" + result.output.substr(0, 4096)));

    Fd cleaned{open(output.c_str(), O_RDONLY | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC)};
    struct stat info{};
    if (cleaned.value < 0 || fstat(cleaned.value, &info) != 0 || !S_ISREG(info.st_mode) ||
        info.st_nlink != 1 || (before.st_size > 0 && info.st_size == 0))
        return failed(std::string{i18n::tr("mat2 did not produce a usable cleaned copy")});
    if (fchmod(cleaned.value, 0600) != 0 || fsync(cleaned.value) != 0)
        return io_error();
    // Never replace an existing file, link or directory, even if created during cleaning.
    for (unsigned index = 0; index < 10000; ++index) {
        if (token.cancelled())
            return failed(std::string{i18n::tr("Metadata cleaning cancelled")});
        const auto name =
            stem + ".cleaned" + (index == 0 ? "" : "-" + std::to_string(index)) + extension;
        if (renameat2(AT_FDCWD, output.c_str(), parent.value, name.c_str(), RENAME_NOREPLACE) == 0)
            return {source.parent_path() / name, {}};
        if (errno != EEXIST)
            return io_error();
    }
    return failed(std::string{i18n::tr("Too many existing cleaned copies; rename one and retry")});
}
}  // namespace rummage::platform
