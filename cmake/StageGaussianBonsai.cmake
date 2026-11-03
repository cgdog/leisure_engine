# Optional local-only test asset staging. No downloads or Python build dependency.
# The caller supplies the pinned checksum and revision-specific cache directory.
foreach(required IN ITEMS BONSAI_CACHE_DIR BONSAI_OUTPUT_DIR BONSAI_SHA256)
    if(NOT DEFINED ${required} OR "${${required}}" STREQUAL "")
        message(FATAL_ERROR "Missing ${required} for Bonsai staging")
    endif()
endforeach()

set(source "${BONSAI_CACHE_DIR}/bonsai.ply")
if(NOT EXISTS "${source}")
    return() # Offline builds and --synthetic do not require the external asset.
endif()
file(SHA256 "${source}" source_hash)
if(NOT source_hash STREQUAL BONSAI_SHA256)
    message(WARNING "Ignoring invalid Bonsai cache; run tools/fetch_gaussian_bonsai.py to repair it")
    return()
endif()

file(MAKE_DIRECTORY "${BONSAI_OUTPUT_DIR}")
set(destination "${BONSAI_OUTPUT_DIR}/bonsai.ply")
set(destination_hash "")
if(EXISTS "${destination}")
    file(SHA256 "${destination}" destination_hash)
endif()
if(NOT destination_hash STREQUAL BONSAI_SHA256)
    file(COPY_FILE "${source}" "${destination}" ONLY_IF_DIFFERENT)
    message(STATUS "Staged cached Bonsai: ${destination}")
endif()
foreach(name IN ITEMS SOURCE-README.md bonsai-alignment.json)
    if(EXISTS "${BONSAI_CACHE_DIR}/${name}")
        file(COPY_FILE "${BONSAI_CACHE_DIR}/${name}"
            "${BONSAI_OUTPUT_DIR}/${name}" ONLY_IF_DIFFERENT)
    endif()
endforeach()
