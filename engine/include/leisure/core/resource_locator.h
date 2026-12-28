#pragma once

#include "leisure/core/runtime_paths.h"

#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace leisure {

/** Filesystem access permitted through a resource mount. */
enum class ResourceMountAccess {
    /** Resources may be read but not written through runtime APIs. */
    ReadOnly,
    /** Resources may be read and written through runtime APIs. */
    ReadWrite,
};

/** Description of one named logical-resource mount. */
struct ResourceMount {
    /** URI scheme without the `://` separator, such as `game`. */
    std::string scheme;
    /** Normalized absolute filesystem directory backing the mount. */
    std::filesystem::path root;
    /** Access policy enforced by resource consumers. */
    ResourceMountAccess access = ResourceMountAccess::ReadOnly;
};

/** Error category returned by ResourceLocator::Resolve. */
enum class ResourceLocationError {
    /** Resolution succeeded. */
    None,
    /** The supplied logical identifier was empty. */
    EmptyIdentifier,
    /** The identifier did not use the required `scheme://path` form. */
    InvalidIdentifier,
    /** No mount exists for the requested scheme. */
    UnknownScheme,
    /** The identifier named a mount root rather than a resource. */
    EmptyResourcePath,
    /** Normalization or symlink resolution escaped the selected mount. */
    EscapesMount,
};

/** Structured result of resolving one logical resource identifier. */
struct ResourceLocation {
    /** Original logical identifier supplied by the caller. */
    std::string identifier;
    /** Parsed mount scheme. */
    std::string scheme;
    /** Logical path relative to the selected mount. */
    std::filesystem::path relative_path;
    /** Normalized absolute root of the selected mount. */
    std::filesystem::path mount_root;
    /** Normalized absolute filesystem candidate. */
    std::filesystem::path physical_path;
    /** Access policy inherited from the selected mount. */
    ResourceMountAccess access = ResourceMountAccess::ReadOnly;
    /** Resolution error, or ResourceLocationError::None on success. */
    ResourceLocationError error = ResourceLocationError::InvalidIdentifier;
    /** True when the physical resource currently exists. */
    bool exists = false;

    /** Returns true when the identifier resolved inside a known mount. */
    bool IsValid() const { return error == ResourceLocationError::None; }
};

/**
 * Resolves stable `scheme://path` resource identifiers through unique named
 * filesystem mounts without consulting the process working directory.
 */
class ResourceLocator {
public:
    /** Creates a locator without mounts. */
    ResourceLocator() = default;

    /**
     * Creates a locator with the standard engine, game, user, and cache mounts.
     *
     * @param paths Runtime roots used to back the standard schemes.
     */
    explicit ResourceLocator(const RuntimePaths& paths);

    /**
     * Adds a unique named mount.
     *
     * @param mount Mount description with a valid lowercase URI scheme and an
     * absolute root.
     * @param error Receives a diagnostic when validation fails.
     * @return true when the mount was added.
     */
    bool Mount(ResourceMount mount, std::string* error = nullptr);

    /**
     * Adds or atomically replaces a named mount after validating the complete
     * replacement description.
     *
     * @return true when the resulting mount was installed.
     */
    bool SetMount(ResourceMount mount, std::string* error = nullptr);

    /**
     * Removes a mount by scheme.
     *
     * @return true when a mount existed and was removed.
     */
    bool Unmount(std::string_view scheme);

    /** Returns all mounts sorted by scheme for deterministic diagnostics. */
    std::vector<ResourceMount> GetMounts() const;

    /** Returns the named mount or nullptr when the scheme is not mounted. */
    const ResourceMount* FindMount(std::string_view scheme) const;

    /**
     * Resolves a UTF-8 logical resource identifier and validates its mount boundary.
     * Missing files still produce a valid location containing their candidate
     * physical path.
     */
    ResourceLocation Resolve(std::string_view identifier) const;

    /** Returns a human-readable diagnostic for a resolution result. */
    static std::string Describe(const ResourceLocation& location);

private:
    /** Parses and validates the mount-relative path of an identifier. */
    static bool ResolveRelativePath(std::string_view relative,
                                    ResourceLocation* result);
    /** Resolves the physical path and enforces mount containment. */
    static void ResolvePhysicalPath(const ResourceMount& mount,
                                    ResourceLocation* result);
    std::unordered_map<std::string, ResourceMount> mounts_;
};

}  // namespace leisure
