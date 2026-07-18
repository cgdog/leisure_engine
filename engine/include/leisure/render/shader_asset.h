#pragma once

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "leisure/render/renderer.h"

namespace leisure {

class ResourceLocator;

/** Tracks when every in-flight frame slot has passed a resource retirement. */
class FrameSlotRetirement {
public:
    explicit FrameSlotRetirement(uint32_t frame_slot_count = 0)
        : pending_slots_(frame_slot_count, true) {}

    void Complete(uint32_t frame_slot) {
        if (frame_slot < pending_slots_.size()) {
            pending_slots_[frame_slot] = false;
        }
    }
    bool IsReady() const {
        return std::find(pending_slots_.begin(), pending_slots_.end(), true) ==
               pending_slots_.end();
    }
    uint32_t PendingCount() const {
        return static_cast<uint32_t>(
            std::count(pending_slots_.begin(), pending_slots_.end(), true));
    }

private:
    std::vector<bool> pending_slots_;
};

/** Stable failure categories produced while loading a `.leshader` asset. */
enum class ShaderAssetError {
    None,
    InvalidIdentifier,
    MissingFile,
    ReadFailed,
    InvalidJson,
    InvalidSchema,
    InvalidReference,
};

/** Parsed Shader description plus logical-resource diagnostics. */
struct ShaderAssetLoadResult {
    ShaderDesc desc;
    std::string identifier;
    ShaderAssetError error = ShaderAssetError::InvalidIdentifier;
    std::string message;

    bool IsValid() const { return error == ShaderAssetError::None; }
    explicit operator bool() const { return IsValid(); }
};

/** Result of recursively validating one Slang source dependency graph. */
struct ShaderDependencyValidationResult {
    std::vector<std::string> dependencies;
    ShaderAssetError error = ShaderAssetError::InvalidIdentifier;
    std::string message;

    bool IsValid() const { return error == ShaderAssetError::None; }
    explicit operator bool() const { return IsValid(); }
};

/**
 * Loads and validates a `.leshader` JSON resource through ResourceLocator.
 * Relative stage references are resolved inside the asset's logical mount.
 */
ShaderAssetLoadResult LoadShaderAsset(
    const ResourceLocator& locator, std::string_view identifier);

/** Validates every recursive `#include` inside the source's logical mount. */
ShaderDependencyValidationResult ValidateShaderSourceDependencies(
    const ResourceLocator& locator, std::string_view source_identifier);

/** Validates declared Shader properties against the union of pass layouts. */
bool ValidateShaderPropertyLayouts(
    const ShaderDesc& desc, const std::vector<ShaderLayout>& pass_layouts,
    std::string* error = nullptr);

/** Validates supplied material values and textures against Shader properties. */
bool ValidateShaderMaterialParameters(
    const ShaderDesc& desc, const MaterialParameters& parameters,
    std::string* error = nullptr);

/** Summary of deterministic Material parameter migration to a Shader schema. */
struct MaterialSchemaMigrationReport {
    uint32_t preserved = 0;
    uint32_t defaults_added = 0;
    uint32_t type_resets = 0;
    uint32_t removed = 0;

    bool Changed() const {
        return defaults_added != 0 || type_resets != 0 || removed != 0;
    }

    /** Returns true when migration discarded or reset authored data. */
    bool IsLossy() const { return type_resets != 0 || removed != 0; }
};

/**
 * Produces parameters conforming to the declared Shader property schema.
 * Buffers are preserved because they represent non-property renderer bindings.
 */
bool MigrateShaderMaterialParameters(
    const ShaderDesc& desc, const MaterialParameters& source,
    MaterialParameters* migrated,
    MaterialSchemaMigrationReport* report = nullptr,
    std::string* diagnostic = nullptr);

/** Migrates sparse instance overrides without materializing parent defaults. */
bool MigrateShaderMaterialOverrides(
    const ShaderDesc& desc, const MaterialParameters& source,
    MaterialParameters* migrated,
    MaterialSchemaMigrationReport* report = nullptr);

/** Validates and canonicalizes a material-selected Shader keyword set. */
bool NormalizeShaderKeywords(
    const std::vector<std::string>& declared_keywords,
    const std::vector<std::string>& requested_keywords,
    std::vector<std::string>* normalized_keywords,
    std::string* error = nullptr);

/** Builds an unambiguous stable key from an already normalized keyword set. */
std::string BuildShaderKeywordVariantKey(
    const std::vector<std::string>& normalized_keywords);

}  // namespace leisure
