#!/bin/bash
# Compile all Slang shaders to SPIR-V
# Requires slangc (comes with Vulkan SDK)

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$SCRIPT_DIR"

# Find slangc
SLANGC="slangc"
if [ -n "$VULKAN_SDK" ]; then
    SLANGC="$VULKAN_SDK/bin/slangc"
fi

echo "Using slangc: $SLANGC"
echo "Compiling shaders in: $SCRIPT_DIR"
echo ""

# Compile every .slang file, including organized subdirectories.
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
        fi
        echo ""
    fi
done < <(find . -type f -name '*.slang' | sort)

echo "Done!"
