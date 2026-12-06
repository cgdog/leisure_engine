#!/bin/bash
# Compile all Slang shaders to SPIR-V
# Requires slangc from a Slang SDK.

set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

# Find slangc, preferring the explicitly selected standalone Slang SDK.
if [ -n "${LEISURE_SLANGC_EXECUTABLE:-}" ]; then
    SLANGC="$LEISURE_SLANGC_EXECUTABLE"
elif [ -n "${SLANGC:-}" ]; then
    :
elif [ -n "${SLANG_ROOT:-}" ] && [ -x "$SLANG_ROOT/bin/slangc" ]; then
    SLANGC="$SLANG_ROOT/bin/slangc"
elif command -v slangc >/dev/null 2>&1; then
    SLANGC="$(command -v slangc)"
elif [ -n "${VULKAN_SDK:-}" ] && [ -x "$VULKAN_SDK/bin/slangc" ]; then
    SLANGC="$VULKAN_SDK/bin/slangc"
else
    echo "slangc not found. Set SLANG_ROOT or LEISURE_SLANGC_EXECUTABLE." >&2
    exit 127
fi

echo "Using slangc: $SLANGC"
echo "Compiling shaders in: $SCRIPT_DIR"
echo ""

# Compile every .slang file, including organized subdirectories.
failure_count=0
while IFS= read -r slang_file; do
    if [ -f "$slang_file" ]; then
        spv_file="${slang_file%.slang}.spv"
        echo "Compiling $slang_file -> $spv_file"

        # All shaders use "main" as the entry point
        ENTRY="main"

        "$SLANGC" "$slang_file" -target spirv -entry "$ENTRY" -o "$spv_file"

        if [ $? -eq 0 ]; then
            echo "  OK: $spv_file"
        else
            echo "  FAILED: $slang_file"
            failure_count=$((failure_count + 1))
        fi
        echo ""
    fi
done < <(find . -type f -name '*.slang' | sort)

if [ "$failure_count" -ne 0 ]; then
    echo "Failed to compile $failure_count shader(s)"
    exit 1
fi

MANIFEST_TOOL="$SCRIPT_DIR/../../tools/shader_artifact_manifest.py"
if [ -f "$MANIFEST_TOOL" ]; then
    PYTHON="${PYTHON:-python3}"
    "$PYTHON" "$MANIFEST_TOOL" \
        --shader-root "$SCRIPT_DIR" \
        --manifest "$SCRIPT_DIR/shader_artifacts.json" \
        --write \
        --validate
fi

echo "Done!"
