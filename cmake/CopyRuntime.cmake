# Copy only non-system runtime dependencies resolved from this toolchain.
# This runs after linking and also makes a copied application folder usable
# from Explorer, where the MSYS2 development PATH is absent.
set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM windows+pe)
set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL objdump)
set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND "${RUNTIME_DIR}/objdump.exe")
if(POLICY CMP0207)
    cmake_policy(SET CMP0207 NEW)
endif()
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES "${PROGRAM}"
    DIRECTORIES "${RUNTIME_DIR}"
    RESOLVED_DEPENDENCIES_VAR resolved
    UNRESOLVED_DEPENDENCIES_VAR unresolved
    CONFLICTING_DEPENDENCIES_PREFIX conflicts
    POST_EXCLUDE_REGEXES ".*[Ww][Ii][Nn][Dd][Oo][Ww][Ss][/\\\\].*")
if(unresolved)
    message(FATAL_ERROR "Unresolved runtime dependencies for ${PROGRAM}: ${unresolved}")
endif()
foreach(name IN LISTS conflicts_FILENAMES)
    if(EXISTS "${RUNTIME_DIR}/${name}")
        list(APPEND resolved "${RUNTIME_DIR}/${name}")
    else()
        message(FATAL_ERROR "Ambiguous runtime dependency ${name}; no canonical toolchain copy")
    endif()
endforeach()
foreach(dependency IN LISTS resolved)
    get_filename_component(source_dir "${dependency}" DIRECTORY)
    if(NOT source_dir STREQUAL DESTINATION)
        file(COPY "${dependency}" DESTINATION "${DESTINATION}")
    endif()
endforeach()
