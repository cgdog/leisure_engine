#include "leisure/core/resource_locator.h"
#include "core/utf8_path.h"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <system_error>
#include <utility>

namespace leisure {
namespace {

void SetError(std::string* destination, std::string message) {
    if (destination) {
        *destination = std::move(message);
    }
}

std::filesystem::path CanonicalizeExistingPrefix(
    const std::filesystem::path& path, std::error_code& error) {
    error.clear();
    std::filesystem::path existing = path;
    std::filesystem::path missing_suffix;

    while (!existing.empty()) {
        const auto status = std::filesystem::symlink_status(existing, error);
        if (!error && status.type() != std::filesystem::file_type::not_found) {
            const auto canonical = std::filesystem::canonical(existing, error);
            if (error) {
                return {};
            }
            return missing_suffix.empty()
                ? canonical
                : (canonical / missing_suffix).lexically_normal();
        }
        if (error && error != std::errc::no_such_file_or_directory) {
            return {};
        }
        error.clear();

        const auto parent = existing.parent_path();
        if (parent == existing) {
            error = std::make_error_code(std::errc::no_such_file_or_directory);
            return {};
        }
        const auto component = existing.filename();
        missing_suffix = missing_suffix.empty()
            ? component
            : component / missing_suffix;
        existing = parent;
    }

    error = std::make_error_code(std::errc::no_such_file_or_directory);
    return {};
}

std::filesystem::path Normalize(const std::filesystem::path& path) {
    std::error_code error;
    const auto canonical = CanonicalizeExistingPrefix(path, error);
    return error ? path.lexically_normal() : canonical;
}

bool IsValidScheme(std::string_view scheme) {
    if (scheme.empty() ||
        !std::islower(static_cast<unsigned char>(scheme.front()))) {
        return false;
    }
    return std::all_of(
        scheme.begin(), scheme.end(), [](char character) {
            const unsigned char value =
                static_cast<unsigned char>(character);
            return std::islower(value) || std::isdigit(value) ||
                   character == '+' || character == '-' || character == '.';
        });
}

bool IsInsideRoot(const std::filesystem::path& path,
                  const std::filesystem::path& root) {
    const auto normalized_path = Normalize(path);
    const auto normalized_root = Normalize(root);
    if (normalized_path == normalized_root) {
        return true;
    }
    const auto relative = normalized_path.lexically_relative(normalized_root);
    if (relative.empty() || relative.is_absolute()) {
        return false;
    }
    const auto first = relative.begin();
    return first != relative.end() && *first != "..";
}

const char* ErrorName(ResourceLocationError error) {
    switch (error) {
        case ResourceLocationError::None:
            return "none";
        case ResourceLocationError::EmptyIdentifier:
            return "empty identifier";
        case ResourceLocationError::InvalidIdentifier:
            return "invalid identifier";
        case ResourceLocationError::UnknownScheme:
            return "unknown scheme";
        case ResourceLocationError::EmptyResourcePath:
            return "empty resource path";
        case ResourceLocationError::EscapesMount:
            return "escapes mount";
    }
    return "unknown error";
}

}  // namespace

ResourceLocator::ResourceLocator(const RuntimePaths& paths) {
    Mount({"engine", paths.EngineResourceRoot(),
           ResourceMountAccess::ReadOnly});
    Mount({"game", paths.GameResourceRoot(), ResourceMountAccess::ReadOnly});
    Mount({"user", paths.UserDataRoot(), ResourceMountAccess::ReadWrite});
    Mount({"cache", paths.CacheRoot(), ResourceMountAccess::ReadWrite});
}

bool ResourceLocator::Mount(ResourceMount mount, std::string* error) {
    if (!IsValidScheme(mount.scheme)) {
        SetError(error, "resource mount scheme must be lowercase and URI-safe");
        return false;
    }
    if (mount.root.empty() || !mount.root.is_absolute()) {
        SetError(error, "resource mount root must be an absolute path");
        return false;
    }
    if (mounts_.contains(mount.scheme)) {
        SetError(error, "resource mount already exists: " + mount.scheme);
        return false;
    }
    mount.root = Normalize(mount.root);
    mounts_.emplace(mount.scheme, std::move(mount));
    return true;
}

bool ResourceLocator::SetMount(ResourceMount mount, std::string* error) {
    if (!IsValidScheme(mount.scheme)) {
        SetError(error, "resource mount scheme must be lowercase and URI-safe");
        return false;
    }
    if (mount.root.empty() || !mount.root.is_absolute()) {
        SetError(error, "resource mount root must be an absolute path");
        return false;
    }
    mount.root = Normalize(mount.root);
    mounts_.insert_or_assign(mount.scheme, std::move(mount));
    return true;
}

bool ResourceLocator::Unmount(std::string_view scheme) {
    return mounts_.erase(std::string(scheme)) > 0;
}

std::vector<ResourceMount> ResourceLocator::GetMounts() const {
    std::vector<ResourceMount> result;
    result.reserve(mounts_.size());
    for (const auto& [scheme, mount] : mounts_) {
        (void)scheme;
        result.push_back(mount);
    }
    std::sort(result.begin(), result.end(),
              [](const ResourceMount& left, const ResourceMount& right) {
                  return left.scheme < right.scheme;
              });
    return result;
}

const ResourceMount* ResourceLocator::FindMount(std::string_view scheme) const {
    const auto found = mounts_.find(std::string(scheme));
    return found == mounts_.end() ? nullptr : &found->second;
}

bool ResourceLocator::ResolveRelativePath(std::string_view relative,
                                          ResourceLocation* result) {
    if (relative.empty()) {
        result->error = ResourceLocationError::EmptyResourcePath;
        return false;
    }
    result->relative_path = PathFromUtf8(relative).lexically_normal();
    if (result->relative_path.empty() || result->relative_path.is_absolute() ||
        result->relative_path.has_root_name()) {
        result->error = ResourceLocationError::InvalidIdentifier;
        return false;
    }
    return true;
}

void ResourceLocator::ResolvePhysicalPath(const ResourceMount& mount,
                                          ResourceLocation* result) {
    const auto candidate = mount.root / result->relative_path;
    std::error_code canonical_error;
    result->physical_path =
        CanonicalizeExistingPrefix(candidate, canonical_error);
    if (canonical_error) {
        // Containment cannot be proven safely when canonicalization fails
        // (notably for inaccessible or unsupported directory symlinks).
        result->physical_path = candidate.lexically_normal();
        result->error = ResourceLocationError::EscapesMount;
        return;
    }
    if (!IsInsideRoot(result->physical_path, mount.root)) {
        result->error = ResourceLocationError::EscapesMount;
        return;
    }
    std::error_code filesystem_error;
    result->exists = std::filesystem::exists(
        result->physical_path, filesystem_error);
    result->error = ResourceLocationError::None;
}

ResourceLocation ResourceLocator::Resolve(std::string_view identifier) const {
    ResourceLocation result;
    result.identifier = std::string(identifier);
    if (identifier.empty()) {
        result.error = ResourceLocationError::EmptyIdentifier;
        return result;
    }

    constexpr std::string_view separator = "://";
    const size_t separator_index = identifier.find(separator);
    if (separator_index == std::string_view::npos || separator_index == 0) {
        result.error = ResourceLocationError::InvalidIdentifier;
        return result;
    }
    result.scheme = std::string(identifier.substr(0, separator_index));
    if (!IsValidScheme(result.scheme)) {
        result.error = ResourceLocationError::InvalidIdentifier;
        return result;
    }

    const ResourceMount* mount = FindMount(result.scheme);
    if (!mount) {
        result.error = ResourceLocationError::UnknownScheme;
        return result;
    }
    result.mount_root = mount->root;
    result.access = mount->access;

    const std::string_view relative =
        identifier.substr(separator_index + separator.size());
    if (!ResolveRelativePath(relative, &result)) {
        return result;
    }
    ResolvePhysicalPath(*mount, &result);
    return result;
}

std::string ResourceLocator::Describe(const ResourceLocation& location) {
    const auto utf8_path = [](const std::filesystem::path& path) {
        const auto utf8 = path.u8string();
        return std::string(reinterpret_cast<const char*>(utf8.data()),
                           utf8.size());
    };
    std::ostringstream stream;
    stream << "resource '" << location.identifier << "'";
    if (!location.scheme.empty()) {
        stream << ", scheme '" << location.scheme << "'";
    }
    if (!location.mount_root.empty()) {
        stream << ", mount '" << utf8_path(location.mount_root) << "'";
    }
    if (!location.physical_path.empty()) {
        stream << ", resolved '" << utf8_path(location.physical_path) << "'";
    }
    stream << ", status: " << ErrorName(location.error);
    if (location.IsValid()) {
        stream << (location.exists ? " (exists)" : " (missing)");
    }
    return stream.str();
}

}  // namespace leisure
