#include "shader_compiler.h"
#include "core/utf8_path.h"

#include <leisure/core/logger.h>

#include <slang/slang-com-ptr.h>
#include <slang/slang.h>

#include <algorithm>
#include <chrono>
#include <fstream>
#include <functional>
#include <iomanip>
#include <mutex>
#include <sstream>
#include <string_view>
#include <system_error>
#include <unordered_map>
#include <unordered_set>
#include <utility>

namespace leisure {
namespace {

uint64_t StableHashString(std::string_view value) {
    uint64_t hash = 14695981039346656037ull;
    for (char c : value) {
        hash ^= static_cast<uint8_t>(c);
        hash *= 1099511628211ull;
    }
    return hash;
}

std::string HexHash(uint64_t value) {
    std::ostringstream stream;
    stream << std::hex << std::setw(16) << std::setfill('0') << value;
    return stream.str();
}

std::vector<RHIShaderDefine> SortedDefines(
    const std::vector<RHIShaderDefine>& defines) {
    std::vector<RHIShaderDefine> sorted = defines;
    std::sort(
        sorted.begin(), sorted.end(),
        [](const RHIShaderDefine& lhs, const RHIShaderDefine& rhs) {
            if (lhs.name != rhs.name) {
                return lhs.name < rhs.name;
            }
            return lhs.value < rhs.value;
        });
    return sorted;
}

void AppendDefineArguments(std::vector<std::string>* arguments,
                           const std::vector<RHIShaderDefine>& defines) {
    if (!arguments) {
        return;
    }
    for (const RHIShaderDefine& define : SortedDefines(defines)) {
        if (define.name.empty()) {
            continue;
        }
        std::string argument = "-D" + define.name;
        if (!define.value.empty()) {
            argument += "=" + define.value;
        }
        arguments->push_back(std::move(argument));
    }
}

const char* SlangTargetName(RHIShaderTarget target) noexcept {
    switch (target) {
        case RHIShaderTarget::DXIL:
            return "dxil";
        case RHIShaderTarget::MetalMSL:
            return "metal";
        case RHIShaderTarget::SPIRV:
            return "spirv";
        case RHIShaderTarget::WGSL:
        case RHIShaderTarget::Unknown:
        default:
            return nullptr;
    }
}

std::filesystem::path NormalizePathForKey(const std::filesystem::path& path) {
    std::error_code error;
    std::filesystem::path normalized =
        std::filesystem::weakly_canonical(path, error);
    if (!error) {
        return normalized;
    }

    normalized = std::filesystem::absolute(path, error);
    if (!error) {
        return normalized.lexically_normal();
    }
    return path.lexically_normal();
}

void SkipWhitespace(std::string_view line, size_t* index) {
    while (*index < line.size() &&
           (line[*index] == ' ' || line[*index] == '\t')) {
        ++(*index);
    }
}

bool ParseIncludeDirective(std::string_view line,
                           std::filesystem::path* include_path,
                           bool* is_quoted) {
    if (!include_path || !is_quoted) {
        return false;
    }

    size_t index = 0;
    SkipWhitespace(line, &index);
    if (index >= line.size() || line[index] != '#') {
        return false;
    }
    ++index;
    SkipWhitespace(line, &index);

    constexpr std::string_view kInclude = "include";
    if (line.substr(index, kInclude.size()) != kInclude) {
        return false;
    }
    index += kInclude.size();
    SkipWhitespace(line, &index);
    if (index >= line.size()) {
        return false;
    }

    const char open = line[index];
    char close = '\0';
    if (open == '"') {
        close = '"';
        *is_quoted = true;
    } else if (open == '<') {
        close = '>';
        *is_quoted = false;
    } else {
        return false;
    }
    ++index;

    const size_t end = line.find(close, index);
    if (end == std::string_view::npos || end == index) {
        return false;
    }

    *include_path = PathFromUtf8(line.substr(index, end - index));
    return true;
}

struct ShaderDependencyScanResult {
    std::vector<std::filesystem::path> dependencies;
    bool complete = true;
};

void ScanShaderDependencies(
    const std::filesystem::path& source_path,
    std::unordered_set<std::string>* scanned_files,
    std::unordered_set<std::string>* emitted_dependencies,
    ShaderDependencyScanResult* result) {
    if (!scanned_files || !emitted_dependencies || !result) {
        return;
    }

    const std::filesystem::path normalized_source =
        NormalizePathForKey(source_path);
    const std::string source_key = PathToUtf8(normalized_source);
    if (!scanned_files->insert(source_key).second) {
        return;
    }

    std::ifstream file(normalized_source);
    if (!file) {
        result->complete = false;
        return;
    }

    std::string line;
    while (std::getline(file, line)) {
        std::filesystem::path include_path;
        bool is_quoted = false;
        if (!ParseIncludeDirective(line, &include_path, &is_quoted)) {
            continue;
        }

        const std::filesystem::path resolved_include =
            NormalizePathForKey(normalized_source.parent_path() /
                                include_path);
        std::error_code error;
        if (!std::filesystem::is_regular_file(resolved_include, error)) {
            if (is_quoted) {
                result->complete = false;
            }
            continue;
        }

        const std::string dependency_key = PathToUtf8(resolved_include);
        if (emitted_dependencies->insert(dependency_key).second) {
            result->dependencies.push_back(resolved_include);
        }
        ScanShaderDependencies(
            resolved_include, scanned_files, emitted_dependencies, result);
    }
}

struct ArtifactCacheFile {
    std::filesystem::path path;
    std::filesystem::file_time_type last_write_time;
    uintmax_t size = 0;
};

bool RemoveArtifactCacheFile(const ArtifactCacheFile& file,
                             ShaderArtifactCacheCleanupResult* result) {
    if (!result) {
        return false;
    }

    std::error_code error;
    if (!std::filesystem::remove(file.path, error)) {
        return false;
    }
    ++result->removed_files;
    result->removed_bytes += file.size;
    return true;
}

bool IsInArtifactCacheDirectory(const std::filesystem::path& path) {
    std::error_code error;
    const std::filesystem::path cache_directory =
        std::filesystem::weakly_canonical(
            ShaderCompiler::BuildArtifactCacheDirectory(), error);
    if (error) {
        return false;
    }
    const std::filesystem::path parent =
        std::filesystem::weakly_canonical(path.parent_path(), error);
    if (error) {
        return false;
    }
    return parent == cache_directory;
}

void CleanupArtifactCacheOnceIfNeeded(
    const std::filesystem::path& artifact_path) {
    if (!IsInArtifactCacheDirectory(artifact_path)) {
        return;
    }

    static std::once_flag cleanup_once;
    std::call_once(cleanup_once, [] {
        const ShaderArtifactCacheCleanupResult result =
            ShaderCompiler::CleanupArtifactCache();
        if (result.removed_files > 0) {
            LOG_DEBUG(
                "Cleaned {} shader artifact cache files ({} bytes)",
                result.removed_files,
                result.removed_bytes);
        }
    });
}

template <typename T>
ShaderCompilerResult<T> ShaderSuccess(T value) {
    ShaderCompilerResult<T> result;
    result.value = std::move(value);
    return result;
}

template <typename T>
ShaderCompilerResult<T> ShaderFailure(ShaderCompilerError error,
                                      std::string message) {
    ShaderCompilerResult<T> result;
    result.error = error;
    result.message = std::move(message);
    return result;
}

ShaderCompilerResult<std::string> ReadTextFile(
    const std::filesystem::path& path) {
    std::ifstream file(path);
    if (!file) {
        return ShaderFailure<std::string>(
            ShaderCompilerError::ArtifactReadFailed,
            "Cannot open shader artifact: " + PathToUtf8(path));
    }
    std::ostringstream stream;
    stream << file.rdbuf();
    if (file.bad()) {
        return ShaderFailure<std::string>(
            ShaderCompilerError::ArtifactReadFailed,
            "Failed to read shader artifact: " + PathToUtf8(path));
    }
    return ShaderSuccess(stream.str());
}

std::string SlangDiagnostics(slang::IBlob* blob) {
    if (!blob || !blob->getBufferPointer()) return {};
    return std::string(
        static_cast<const char*>(blob->getBufferPointer()),
        blob->getBufferSize());
}

std::vector<RHIShaderDefine> BuildInProcessDefines(
    RHIShaderTarget target, const ShaderCompileOptions& options) {
    std::vector<RHIShaderDefine> defines = options.defines;
    switch (target) {
        case RHIShaderTarget::DXIL:
            defines.push_back({"LE_SHADER_TARGET_D3D12", "1"});
            defines.push_back({"LE_SHADER_TARGET_VULKAN", "0"});
            defines.push_back({"LE_SHADER_TARGET_METAL", "0"});
            break;
        case RHIShaderTarget::MetalMSL:
            defines.push_back({"LE_SHADER_TARGET_D3D12", "0"});
            defines.push_back({"LE_SHADER_TARGET_METAL", "1"});
            defines.push_back({"LE_SHADER_TARGET_VULKAN", "0"});
            break;
        case RHIShaderTarget::SPIRV:
            defines.push_back({"LE_SHADER_TARGET_D3D12", "0"});
            defines.push_back({"LE_SHADER_TARGET_VULKAN", "1"});
            defines.push_back({"LE_SHADER_TARGET_METAL", "0"});
            break;
        case RHIShaderTarget::WGSL:
        case RHIShaderTarget::Unknown:
            break;
    }
    return SortedDefines(defines);
}

struct InProcessSlangCompiler {
    struct CachedSession {
        Slang::ComPtr<slang::ISession> session;
        std::unordered_map<std::string, uint64_t> file_revisions;
    };
    InProcessSlangCompiler() {
        if (SLANG_FAILED(slang::createGlobalSession(global.writeRef()))) {
            global.setNull();
        }
    }

    std::mutex mutex;
    Slang::ComPtr<slang::IGlobalSession> global;
    std::unordered_map<std::string, CachedSession> sessions;
};

InProcessSlangCompiler& SharedInProcessSlangCompiler() {
    static InProcessSlangCompiler compiler;
    return compiler;
}

std::string BuildInProcessSessionKey(
    RHIShaderTarget target, SlangProfileID profile,
    std::string_view search_path,
    const std::vector<RHIShaderDefine>& defines,
    bool enable_debug_info) {
    std::ostringstream stream;
    stream << static_cast<uint32_t>(target) << ':'
           << static_cast<uint32_t>(profile) << ':'
           << enable_debug_info << ':' << search_path.size() << ':'
           << search_path;
    for (const RHIShaderDefine& define : defines) {
        stream << '|' << define.name.size() << ':' << define.name << '='
               << define.value.size() << ':' << define.value;
    }
    return stream.str();
}

ShaderCompilerResult<std::vector<uint8_t>> CompileSlangInProcess(
    const std::string& input_path, RHIShaderTarget target,
    const std::string& entry_point,
    const ShaderCompileOptions& options) {
    const auto source = ReadTextFile(PathFromUtf8(input_path));
    if (!source) {
        return ShaderFailure<std::vector<uint8_t>>(
            source.error, source.message);
    }

    InProcessSlangCompiler& compiler = SharedInProcessSlangCompiler();
    std::lock_guard<std::mutex> lock(compiler.mutex);
    if (!compiler.global) {
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::CompilerUnavailable,
            "Failed to create the in-process Slang compiler session");
    }

    slang::TargetDesc target_desc{};
    switch (target) {
        case RHIShaderTarget::DXIL:
            target_desc.format = SLANG_DXIL;
            target_desc.profile = compiler.global->findProfile("sm_6_0");
            break;
        case RHIShaderTarget::MetalMSL:
            target_desc.format = SLANG_METAL;
            break;
        case RHIShaderTarget::SPIRV:
            target_desc.format = SLANG_SPIRV;
            target_desc.profile =
                compiler.global->findProfile("spirv_1_5");
            break;
        case RHIShaderTarget::WGSL:
        case RHIShaderTarget::Unknown:
            return ShaderFailure<std::vector<uint8_t>>(
                ShaderCompilerError::InvalidTarget,
                "A concrete Slang shader target is required");
    }

    std::vector<slang::CompilerOptionEntry> compiler_options;
    if (options.enable_debug_info) {
        slang::CompilerOptionEntry debug{};
        debug.name = slang::CompilerOptionName::DebugInformation;
        debug.value.kind = slang::CompilerOptionValueKind::Int;
        debug.value.intValue0 = SLANG_DEBUG_INFO_LEVEL_STANDARD;
        compiler_options.push_back(debug);
    }
    if (target == RHIShaderTarget::MetalMSL) {
        slang::CompilerOptionEntry warning{};
        warning.name = slang::CompilerOptionName::DisableWarning;
        warning.value.kind = slang::CompilerOptionValueKind::String;
        warning.value.stringValue0 = "40100";
        compiler_options.push_back(warning);
    }
    target_desc.compilerOptionEntries = compiler_options.data();
    target_desc.compilerOptionEntryCount =
        static_cast<uint32_t>(compiler_options.size());

    const auto shader_path = PathFromUtf8(input_path);
    const std::string search_path = PathToUtf8(shader_path.parent_path());
    const std::vector<RHIShaderDefine> defines =
        BuildInProcessDefines(target, options);
    const std::string session_key = BuildInProcessSessionKey(
        target, target_desc.profile, search_path, defines,
        options.enable_debug_info);

    ShaderDependencyScanResult dependencies;
    std::unordered_set<std::string> scanned, emitted;
    ScanShaderDependencies(shader_path, &scanned, &emitted, &dependencies);
    if (!dependencies.complete) {
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::CompilationFailed,
            "Cannot resolve a quoted shader include used by '" + input_path + "'");
    }
    std::unordered_map<std::string, uint64_t> current_revisions;
    current_revisions.emplace(PathToUtf8(NormalizePathForKey(shader_path)),
                              StableHashString(source.value));
    // A Slang module is shared by all entry points in one source. Its identity
    // includes dependencies, while a changed physical file invalidates the
    // owning session below; changing only its name does not clear Slang's
    // internal source-path/include cache.
    std::string module_key = session_key + '|' + input_path + '|' + source.value;
    for (const auto& dependency : dependencies.dependencies) {
        const auto contents = ReadTextFile(dependency);
        if (!contents) {
            return ShaderFailure<std::vector<uint8_t>>(
                ShaderCompilerError::CompilationFailed,
                "Cannot read a shader include used by '" + input_path + "': " + contents.message);
        }
        const auto path = PathToUtf8(dependency);
        current_revisions.emplace(path, StableHashString(contents.value));
        module_key += "|include:" + path + '|' + contents.value;
    }
    auto& cached = compiler.sessions[session_key];
    bool changed = !cached.session;
    for (const auto& [path, previous] : cached.file_revisions) {
        const auto current = current_revisions.find(path);
        if (current != current_revisions.end()) {
            if (current->second != previous) { changed = true; break; }
        } else {
            const auto contents = ReadTextFile(PathFromUtf8(path));
            if (!contents || StableHashString(contents.value) != previous) {
                changed = true;
                break;
            }
        }
    }
    Slang::ComPtr<slang::ISession> session;
    if (!changed) {
        session = cached.session;
    } else {
        const char* search_paths[] = {search_path.c_str()};
        std::vector<slang::PreprocessorMacroDesc> macros;
        macros.reserve(defines.size());
        for (const RHIShaderDefine& define : defines) {
            macros.push_back({define.name.c_str(), define.value.c_str()});
        }
        slang::SessionDesc session_desc{};
        session_desc.defaultMatrixLayoutMode =
            SLANG_MATRIX_LAYOUT_COLUMN_MAJOR;
        session_desc.targets = &target_desc;
        session_desc.targetCount = 1;
        session_desc.searchPaths = search_paths;
        session_desc.searchPathCount = 1;
        session_desc.preprocessorMacros = macros.data();
        session_desc.preprocessorMacroCount =
            static_cast<SlangInt>(macros.size());
        if (SLANG_FAILED(compiler.global->createSession(
                session_desc, session.writeRef())) ||
            !session) {
            return ShaderFailure<std::vector<uint8_t>>(
                ShaderCompilerError::CompilerUnavailable,
                "Failed to create an in-process Slang target session");
        }
        cached.session = session;
        cached.file_revisions.clear();
    }
    for (const auto& [path, revision] : current_revisions)
        cached.file_revisions.insert_or_assign(path, revision);
    const std::string module_name =
        "leisure_compile_" + HexHash(StableHashString(module_key));
    Slang::ComPtr<slang::IBlob> diagnostics;
    slang::IModule* module = session->loadModuleFromSourceString(
        module_name.c_str(), input_path.c_str(), source.value.c_str(),
        diagnostics.writeRef());
    if (!module) {
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::CompilationFailed,
            "Slang source load failed for '" + input_path + "': " +
                SlangDiagnostics(diagnostics.get()));
    }

    Slang::ComPtr<slang::IEntryPoint> entry;
    diagnostics.setNull();
    if (SLANG_FAILED(module->findEntryPointByName(
            entry_point.c_str(), entry.writeRef())) ||
        !entry) {
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::CompilationFailed,
            "Slang entry point '" + entry_point + "' was not found in '" +
                input_path + "'");
    }

    slang::IComponentType* components[] = {module, entry.get()};
    Slang::ComPtr<slang::IComponentType> composite;
    diagnostics.setNull();
    if (SLANG_FAILED(session->createCompositeComponentType(
            components, 2, composite.writeRef(), diagnostics.writeRef())) ||
        !composite) {
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::CompilationFailed,
            "Slang composition failed for '" + input_path + "': " +
                SlangDiagnostics(diagnostics.get()));
    }

    Slang::ComPtr<slang::IComponentType> linked;
    diagnostics.setNull();
    if (SLANG_FAILED(composite->link(
            linked.writeRef(), diagnostics.writeRef())) ||
        !linked) {
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::CompilationFailed,
            "Slang link failed for '" + input_path + "': " +
                SlangDiagnostics(diagnostics.get()));
    }

    Slang::ComPtr<slang::IBlob> code;
    diagnostics.setNull();
    if (SLANG_FAILED(linked->getEntryPointCode(
            0, 0, code.writeRef(), diagnostics.writeRef())) ||
        !code || !code->getBufferPointer() || code->getBufferSize() == 0) {
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::CompilationFailed,
            "Slang code generation failed for '" + input_path + "': " +
                SlangDiagnostics(diagnostics.get()));
    }
    const std::string warning_text = SlangDiagnostics(diagnostics.get());
    if (!warning_text.empty()) {
        LOG_WARN("Slang diagnostics for '{}': {}", input_path,
                 warning_text);
    }

    const auto* begin =
        static_cast<const uint8_t*>(code->getBufferPointer());
    return ShaderSuccess(std::vector<uint8_t>(
        begin, begin + code->getBufferSize()));
}

bool WriteBinaryFile(const std::filesystem::path& path,
                     const std::vector<uint8_t>& data) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    file.write(reinterpret_cast<const char*>(data.data()),
               static_cast<std::streamsize>(data.size()));
    return file.good();
}

bool WriteTextFile(const std::filesystem::path& path,
                   std::string_view text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    if (!file) return false;
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
    return file.good();
}

}  // namespace

std::filesystem::path ShaderCompiler::BuildArtifactCacheDirectory() {
    return std::filesystem::temp_directory_path() /
        "leisure_engine_shader_artifacts";
}

std::filesystem::path ShaderCompiler::BuildArtifactCachePath(
    const std::string& cache_key,
    const std::string& extension) {
    std::string normalized_extension = extension;
    if (!normalized_extension.empty() && normalized_extension.front() != '.') {
        normalized_extension.insert(normalized_extension.begin(), '.');
    }

    const std::string hash = HexHash(StableHashString(cache_key));
    return BuildArtifactCacheDirectory() /
        (hash + normalized_extension);
}

std::filesystem::path ShaderCompiler::BuildArtifactCachePath(
    const RHIShaderArtifact& artifact,
    const std::string& extension) {
    return BuildArtifactCachePath(
        BuildRHIShaderArtifactCacheKey(artifact), extension);
}

bool ShaderCompiler::IsCachedArtifactCurrent(
    const std::filesystem::path& source_path,
    const std::filesystem::path& artifact_path) {
    std::error_code error;
    if (artifact_path.empty() ||
        !std::filesystem::is_regular_file(artifact_path, error)) {
        return false;
    }
    if (source_path.empty() ||
        !std::filesystem::is_regular_file(source_path, error)) {
        return false;
    }

    const auto source_time =
        std::filesystem::last_write_time(source_path, error);
    if (error) {
        return false;
    }
    const auto artifact_time =
        std::filesystem::last_write_time(artifact_path, error);
    if (error) {
        return false;
    }
    if (artifact_time < source_time) {
        return false;
    }

    std::unordered_set<std::string> scanned_files;
    std::unordered_set<std::string> emitted_dependencies;
    ShaderDependencyScanResult scan_result;
    ScanShaderDependencies(
        source_path, &scanned_files, &emitted_dependencies, &scan_result);
    if (!scan_result.complete) {
        return false;
    }

    for (const std::filesystem::path& dependency :
         scan_result.dependencies) {
        const auto dependency_time =
            std::filesystem::last_write_time(dependency, error);
        if (error || artifact_time < dependency_time) {
            return false;
        }
    }

    return true;
}

std::vector<std::filesystem::path> ShaderCompiler::CollectSourceDependencies(
    const std::filesystem::path& source_path) {
    std::unordered_set<std::string> scanned_files;
    std::unordered_set<std::string> emitted_dependencies;
    ShaderDependencyScanResult scan_result;
    ScanShaderDependencies(
        source_path, &scanned_files, &emitted_dependencies, &scan_result);
    return scan_result.dependencies;
}

ShaderArtifactCacheCleanupResult ShaderCompiler::CleanupArtifactCache(
    const ShaderArtifactCacheCleanupOptions& options) {
    return CleanupArtifactCache(BuildArtifactCacheDirectory(), options);
}

ShaderArtifactCacheCleanupResult ShaderCompiler::CleanupArtifactCache(
    const std::filesystem::path& cache_directory,
    const ShaderArtifactCacheCleanupOptions& options) {
    ShaderArtifactCacheCleanupResult result;

    std::error_code error;
    if (!std::filesystem::exists(cache_directory, error)) {
        result.cache_directory_missing = true;
        return result;
    }
    if (!std::filesystem::is_directory(cache_directory, error)) {
        return result;
    }

    std::vector<ArtifactCacheFile> remaining_files;
    const auto now = std::filesystem::file_time_type::clock::now();
    const auto age_cutoff = now - options.max_age;
    for (const std::filesystem::directory_entry& entry :
         std::filesystem::directory_iterator(cache_directory, error)) {
        if (error) {
            break;
        }
        const bool is_regular_file = entry.is_regular_file(error);
        if (error) {
            error.clear();
            continue;
        }
        if (!is_regular_file) {
            continue;
        }

        ArtifactCacheFile file;
        file.path = entry.path();
        file.last_write_time = entry.last_write_time(error);
        if (error) {
            error.clear();
            continue;
        }
        file.size = entry.file_size(error);
        if (error) {
            error.clear();
            continue;
        }

        ++result.scanned_files;
        result.scanned_bytes += file.size;
        if (file.last_write_time < age_cutoff) {
            RemoveArtifactCacheFile(file, &result);
            continue;
        }
        remaining_files.push_back(file);
    }

    uintmax_t remaining_bytes =
        result.scanned_bytes > result.removed_bytes
            ? result.scanned_bytes - result.removed_bytes
            : 0;
    if (remaining_bytes <= options.max_total_bytes) {
        return result;
    }

    std::sort(
        remaining_files.begin(), remaining_files.end(),
        [](const ArtifactCacheFile& lhs, const ArtifactCacheFile& rhs) {
            if (lhs.last_write_time != rhs.last_write_time) {
                return lhs.last_write_time < rhs.last_write_time;
            }
            return PathToUtf8(lhs.path) < PathToUtf8(rhs.path);
        });

    for (const ArtifactCacheFile& file : remaining_files) {
        if (remaining_bytes <= options.max_total_bytes) {
            break;
        }
        if (RemoveArtifactCacheFile(file, &result)) {
            remaining_bytes =
                remaining_bytes > file.size ? remaining_bytes - file.size : 0;
        }
    }

    return result;
}

ShaderCompilerResult<std::vector<std::string>>
ShaderCompiler::BuildSlangCompileArguments(
    const std::string& input_path,
    RHIShaderTarget target,
    const std::string& entry_point,
    const std::string& output_path,
    const ShaderCompileOptions& options) {
    const char* target_name = SlangTargetName(target);
    if (!target_name) {
        return ShaderFailure<std::vector<std::string>>(
            ShaderCompilerError::InvalidTarget,
            "A concrete Slang shader target is required");
    }
    std::vector<std::string> arguments = {
        input_path,
        "-target",
        target_name,
         "-entry",
         entry_point,
         "-matrix-layout-column-major",
    };
    if (options.enable_debug_info) {
        arguments.push_back("-g");
    }
    if (target == RHIShaderTarget::MetalMSL) {
        arguments.push_back("-DLE_SHADER_TARGET_METAL=1");
        arguments.push_back("-DLE_SHADER_TARGET_VULKAN=0");
        arguments.push_back("-Wno-40100");
    } else if (target == RHIShaderTarget::DXIL) {
        arguments.push_back("-profile");
        arguments.push_back("sm_6_0");
        arguments.push_back("-DLE_SHADER_TARGET_D3D12=1");
        arguments.push_back("-DLE_SHADER_TARGET_VULKAN=0");
        arguments.push_back("-DLE_SHADER_TARGET_METAL=0");
    } else if (target == RHIShaderTarget::SPIRV) {
        arguments.push_back("-DLE_SHADER_TARGET_VULKAN=1");
        arguments.push_back("-DLE_SHADER_TARGET_METAL=0");
        arguments.push_back("-DLE_SHADER_TARGET_D3D12=0");
    }
    AppendDefineArguments(&arguments, options.defines);
    arguments.push_back("-o");
    arguments.push_back(output_path);
    return ShaderSuccess(std::move(arguments));
}

ShaderCompilerResult<std::vector<uint8_t>>
ShaderCompiler::CompileSlangToBinary(
    const std::string& input_path,
    RHIShaderTarget target,
    const std::string& entry_point,
    const std::string& output_path,
    const ShaderCompileOptions& options) {
    if (target != RHIShaderTarget::SPIRV &&
        target != RHIShaderTarget::DXIL) {
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::InvalidTarget,
            "CompileSlangToBinary requires SPIR-V or DXIL target");
    }
    const auto binary_output = PathFromUtf8(output_path);
    if (!binary_output.empty()) {
        CleanupArtifactCacheOnceIfNeeded(binary_output);
        if (!options.force_recompile &&
            IsCachedArtifactCurrent(PathFromUtf8(input_path), binary_output)) {
            LOG_DEBUG("Using cached shader artifact: {}",
                      PathToUtf8(binary_output));
            return ReadBinaryFile(PathToUtf8(binary_output));
        }
        if (binary_output.has_parent_path()) {
            std::error_code error;
            std::filesystem::create_directories(
                binary_output.parent_path(), error);
            if (error) {
                return ShaderFailure<std::vector<uint8_t>>(
                    ShaderCompilerError::ArtifactWriteFailed,
                    "Failed to create shader artifact directory: " +
                        PathToUtf8(binary_output.parent_path()));
            }
        }
    }

    LOG_INFO("Compiling shader in process: {} -> {}", input_path,
             binary_output.empty() ? "<memory>" : PathToUtf8(binary_output));
    auto bytecode = CompileSlangInProcess(
        input_path, target, entry_point, options);
    if (!bytecode) return bytecode;
    if (!binary_output.empty() &&
        !WriteBinaryFile(binary_output, bytecode.value)) {
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::ArtifactWriteFailed,
            "Failed to write shader artifact: " + PathToUtf8(binary_output));
    }
    LOG_INFO("Shader compiled successfully: {} bytes", bytecode.value.size());
    return bytecode;
}

ShaderCompilerResult<std::string> ShaderCompiler::CompileSlangToMSL(
    const std::string& input_path,
    const std::string& entry_point,
    const std::string& output_path,
    const ShaderCompileOptions& options) {
    const auto msl_output = PathFromUtf8(output_path);
    if (!msl_output.empty()) {
        CleanupArtifactCacheOnceIfNeeded(msl_output);
        if (!options.force_recompile &&
            IsCachedArtifactCurrent(PathFromUtf8(input_path), msl_output)) {
            LOG_DEBUG("Using cached Metal shader artifact: {}",
                      PathToUtf8(msl_output));
            return ReadTextFile(msl_output);
        }
        if (msl_output.has_parent_path()) {
            std::error_code error;
            std::filesystem::create_directories(
                msl_output.parent_path(), error);
            if (error) {
                return ShaderFailure<std::string>(
                    ShaderCompilerError::ArtifactWriteFailed,
                    "Failed to create Metal shader artifact directory: " +
                        PathToUtf8(msl_output.parent_path()));
            }
        }
    }

    LOG_INFO("Compiling Metal shader in process: {} -> {}", input_path,
             msl_output.empty() ? "<memory>" : PathToUtf8(msl_output));
    auto code = CompileSlangInProcess(
        input_path, RHIShaderTarget::MetalMSL, entry_point, options);
    if (!code) {
        return ShaderFailure<std::string>(code.error, code.message);
    }
    std::string source(
        reinterpret_cast<const char*>(code.value.data()), code.value.size());
    while (!source.empty() && source.back() == '\0') source.pop_back();
    if (!msl_output.empty() && !WriteTextFile(msl_output, source)) {
        return ShaderFailure<std::string>(
            ShaderCompilerError::ArtifactWriteFailed,
            "Failed to write Metal shader artifact: " +
                PathToUtf8(msl_output));
    }
    return ShaderSuccess(std::move(source));
}

ShaderCompilerResult<std::vector<uint8_t>> ShaderCompiler::ReadBinaryFile(
    const std::string& filepath) {
    std::ifstream file(PathFromUtf8(filepath), std::ios::binary | std::ios::ate);
    if (!file.is_open()) {
        LOG_ERROR("Failed to open shader artifact: {}", filepath);
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::ArtifactReadFailed,
            "Cannot open shader artifact: " + filepath);
    }

    const std::streamsize size = file.tellg();
    file.seekg(0, std::ios::beg);

    if (size <= 0) {
        LOG_ERROR("Invalid shader artifact size: {} bytes", size);
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::ArtifactReadFailed,
            "Invalid shader artifact size: " + filepath);
    }

    std::vector<uint8_t> bytecode(static_cast<size_t>(size));
    if (!file.read(reinterpret_cast<char*>(bytecode.data()), size)) {
        LOG_ERROR("Failed to read shader artifact: {}", filepath);
        return ShaderFailure<std::vector<uint8_t>>(
            ShaderCompilerError::ArtifactReadFailed,
            "Failed to read shader artifact: " + filepath);
    }

    return ShaderSuccess(std::move(bytecode));
}

}  // namespace leisure
