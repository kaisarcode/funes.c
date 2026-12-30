# CMakeLists.txt
# Summary: Build the Funes library and supported frontends.
#
# Author:  KaisarCode
# Website: https://kaisarcode.com
# License: https://www.gnu.org/licenses/lgpl-3.0.html

cmake_minimum_required(VERSION 3.19)
project(funes LANGUAGES C CXX)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

set(KC_MANIFEST "${CMAKE_CURRENT_SOURCE_DIR}/manifest.json")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${KC_MANIFEST}")
file(READ "${KC_MANIFEST}" KC_MANIFEST_JSON)
string(JSON KC_VERSION GET "${KC_MANIFEST_JSON}" version)
if(NOT KC_VERSION MATCHES "^[0-9]+[.][0-9]+[.][0-9]+$")
    message(FATAL_ERROR "Invalid semantic version in manifest.json")
endif()

if(NOT KC_TARGET MATCHES "^(linux|windows|macos|ios|iossim|android|wasm)/[a-z0-9_]+$")
    message(FATAL_ERROR "Unsupported target: ${KC_TARGET}")
endif()
set(KC_BIN "${CMAKE_CURRENT_SOURCE_DIR}/bin/${KC_TARGET}")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${KC_BIN}")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${KC_BIN}")
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${KC_BIN}")
set(KC_PACKAGE_FILES libfunes.a)

string(JSON KC_EMBDEX_PATH GET "${KC_MANIFEST_JSON}" dependencies embdex path)
string(JSON KC_LIBEMB_PATH GET "${KC_MANIFEST_JSON}" dependencies libemb path)
set(KC_EMBDEX_DIR "${CMAKE_CURRENT_SOURCE_DIR}/${KC_EMBDEX_PATH}")
set(KC_LIBEMB_DIR "${CMAKE_CURRENT_SOURCE_DIR}/${KC_LIBEMB_PATH}")
set(KC_EMBDEX_BIN "${KC_EMBDEX_DIR}/bin/${KC_TARGET}")
set(KC_LIBEMB_BIN "${CMAKE_CURRENT_SOURCE_DIR}/.build/deps/${KC_TARGET}/libemb")
string(JSON KC_EMBDEX_REF GET "${KC_MANIFEST_JSON}" dependencies embdex ref)
string(JSON KC_LIBEMB_REF GET "${KC_MANIFEST_JSON}" dependencies libemb ref)
string(JSON KC_LIBEMB_VERSION GET "${KC_MANIFEST_JSON}" dependencies libemb version)

function(kc_verify_pin root ref name)
    execute_process(COMMAND git -C "${root}" rev-parse HEAD
        OUTPUT_VARIABLE head OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE status ERROR_QUIET)
    if(NOT status EQUAL 0 OR NOT head STREQUAL ref)
        message(FATAL_ERROR "${name} checkout does not match the pinned revision")
    endif()
endfunction()

kc_verify_pin("${KC_EMBDEX_DIR}" "${KC_EMBDEX_REF}" Embdex)
kc_verify_pin("${KC_LIBEMB_DIR}" "${KC_LIBEMB_REF}" libemb)

option(KC_TEST_ONLY "Build native contract tests against packaged artifacts" OFF)
if(KC_TEST_ONLY)
    if(EMSCRIPTEN OR CMAKE_SYSTEM_NAME STREQUAL "iOS")
        message(FATAL_ERROR "The native C test runner requires a native CLI target")
    endif()
    if(WIN32)
        set(KC_TEST_EXT dll)
    elseif(APPLE)
        set(KC_TEST_EXT dylib)
    else()
        set(KC_TEST_EXT so)
    endif()
    if(NOT EXISTS "${KC_BIN}/libfunes.a" OR
        NOT EXISTS "${KC_BIN}/funes${CMAKE_EXECUTABLE_SUFFIX}")
        message(FATAL_ERROR "Missing Funes artifacts; build the target first")
    endif()
    add_library(funes_test_static STATIC IMPORTED)
    set_target_properties(funes_test_static PROPERTIES
        IMPORTED_LOCATION "${KC_BIN}/libfunes.a")
    set(KC_TEST_DEPS "")
    foreach(dep embdex emb)
        set(shared "${KC_BIN}/lib${dep}.${KC_TEST_EXT}")
        if(NOT EXISTS "${shared}")
            message(FATAL_ERROR "Missing test dependency: ${shared}")
        endif()
        add_library(funes_test_${dep} SHARED IMPORTED)
        set_target_properties(funes_test_${dep} PROPERTIES IMPORTED_LOCATION "${shared}")
        if(WIN32)
            if(NOT EXISTS "${KC_BIN}/lib${dep}.dll.a")
                message(FATAL_ERROR "Missing import library: lib${dep}.dll.a")
            endif()
            set_target_properties(funes_test_${dep} PROPERTIES
                IMPORTED_IMPLIB "${KC_BIN}/lib${dep}.dll.a")
        elseif(NOT APPLE)
            set_target_properties(funes_test_${dep} PROPERTIES IMPORTED_NO_SONAME ON)
        endif()
        list(APPEND KC_TEST_DEPS funes_test_${dep})
    endforeach()
    add_executable(funes_test src/test.c)
    set_target_properties(funes_test PROPERTIES
        OUTPUT_NAME funes-test RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}"
        BUILD_RPATH "${KC_BIN}")
    target_link_libraries(funes_test PRIVATE funes_test_static ${KC_TEST_DEPS} m)
    target_include_directories(funes_test PRIVATE src "${KC_EMBDEX_DIR}/src"
        "${KC_LIBEMB_DIR}/src" "${KC_EMBDEX_DIR}/lib/kaisarcode/libhnsw.c/src")
    target_compile_options(funes_test PRIVATE -O2 -Wall -Wextra -Werror)
    target_compile_definitions(funes_test PRIVATE
        "KC_FUNES_VERSION=\"${KC_VERSION}\""
        "KC_FUNES_EMB_REF=\"${KC_LIBEMB_REF}\""
        "KC_FUNES_EMB_VERSION=\"${KC_LIBEMB_VERSION}\"")
    return()
endif()

macro(kc_bundle dir name)
    if(NOT EXISTS "${dir}/${name}")
        message(FATAL_ERROR "Missing ${KC_TARGET} artifact: ${dir}/${name}")
    endif()
    configure_file("${dir}/${name}" "${KC_BIN}/${name}" COPYONLY)
    list(APPEND KC_PACKAGE_FILES "${name}")
endmacro()

if(EMSCRIPTEN OR CMAKE_SYSTEM_NAME STREQUAL "iOS")
    if(EMSCRIPTEN)
        set(KC_LIBEMB_BIN "${KC_LIBEMB_BIN}/out")
    endif()
    kc_bundle("${KC_LIBEMB_BIN}" libemb.a)
    kc_bundle("${KC_EMBDEX_BIN}" libembdex.a)
    set(KC_DEPS "${KC_BIN}/libembdex.a")
    foreach(dep hnsw mmap kv)
        kc_bundle("${KC_EMBDEX_DIR}/.build/deps/${KC_TARGET}" "lib${dep}.a")
        list(APPEND KC_DEPS "${KC_BIN}/lib${dep}.a")
    endforeach()
    list(APPEND KC_DEPS "${KC_BIN}/libemb.a")
else()
    if(WIN32)
        set(KC_EXT dll)
        set(KC_DLL_GCC libgcc_s_seh-1.dll)
        if(KC_TARGET STREQUAL "windows/i686")
            set(KC_DLL_GCC libgcc_s_dw2-1.dll)
        endif()
        foreach(runtime "${KC_DLL_GCC}" libstdc++-6.dll libwinpthread-1.dll)
            execute_process(COMMAND "${CMAKE_CXX_COMPILER}" "-print-file-name=${runtime}"
                OUTPUT_VARIABLE path OUTPUT_STRIP_TRAILING_WHITESPACE)
            if(NOT IS_ABSOLUTE "${path}" OR NOT EXISTS "${path}")
                message(FATAL_ERROR "Windows toolchain runtime not found: ${runtime}")
            endif()
            get_filename_component(directory "${path}" DIRECTORY)
            kc_bundle("${directory}" "${runtime}")
        endforeach()
    elseif(APPLE)
        set(KC_EXT dylib)
        set(KC_RPATH "@loader_path")
    else()
        set(KC_EXT so)
        set(KC_RPATH "$ORIGIN")
    endif()
    foreach(dep embdex emb)
        if(dep STREQUAL "embdex")
            set(KC_DEP_BIN "${KC_EMBDEX_BIN}")
        else()
            set(KC_DEP_BIN "${KC_LIBEMB_BIN}")
        endif()
        kc_bundle("${KC_DEP_BIN}" "lib${dep}.${KC_EXT}")
        add_library(funes_${dep} SHARED IMPORTED)
        set_target_properties(funes_${dep} PROPERTIES
            IMPORTED_LOCATION "${KC_BIN}/lib${dep}.${KC_EXT}")
        if(WIN32)
            kc_bundle("${KC_DEP_BIN}" "lib${dep}.dll.a")
            set_target_properties(funes_${dep} PROPERTIES
                IMPORTED_IMPLIB "${KC_BIN}/lib${dep}.dll.a")
        elseif(NOT APPLE)
            set_target_properties(funes_${dep} PROPERTIES IMPORTED_NO_SONAME ON)
        endif()
        list(APPEND KC_DEPS funes_${dep})
    endforeach()
endif()

add_library(funes_static STATIC src/libfunes.c src/memory.c)
set_target_properties(funes_static PROPERTIES OUTPUT_NAME funes)
target_link_libraries(funes_static PUBLIC ${KC_DEPS})
set(KC_COMPONENTS funes_static)

if(EMSCRIPTEN)
    add_executable(funes_wasm src/libfunes.c src/memory.c)
    set_target_properties(funes_wasm PROPERTIES
        OUTPUT_NAME libfunes SUFFIX ".mjs" LINKER_LANGUAGE CXX)
    target_link_libraries(funes_wasm PRIVATE ${KC_DEPS})
    target_link_options(funes_wasm PRIVATE --no-entry -msimd128
        -sMODULARIZE=1 -sEXPORT_ES6=1 -sALLOW_MEMORY_GROWTH=1
        -sALLOW_TABLE_GROWTH=1 -sFORCE_FILESYSTEM=1
        -sINITIAL_MEMORY=268435456 -sSTACK_SIZE=4194304
        -sEXPORTED_RUNTIME_METHODS=ccall,UTF8ToString,getValue,setValue,addFunction,removeFunction,FS
        -sEXPORTED_FUNCTIONS=_kc_funes_experience,_kc_funes_sleep,_kc_funes_version,_kc_funes_open,_kc_funes_get_config,_kc_funes_set_config,_kc_funes_learn,_kc_funes_search,_kc_funes_get,_kc_funes_list,_kc_funes_revise,_kc_funes_forget,_kc_funes_close,_malloc,_free)
    list(APPEND KC_COMPONENTS funes_wasm)
    list(APPEND KC_PACKAGE_FILES libfunes.mjs libfunes.wasm)
elseif(NOT CMAKE_SYSTEM_NAME STREQUAL "iOS")
    add_library(funes_shared SHARED src/libfunes.c src/memory.c)
    set_target_properties(funes_shared PROPERTIES
        OUTPUT_NAME funes WINDOWS_EXPORT_ALL_SYMBOLS ON
        BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "${KC_RPATH}")
    target_link_libraries(funes_shared PRIVATE ${KC_DEPS})
    list(APPEND KC_PACKAGE_FILES "libfunes.${KC_EXT}")

    add_executable(funes_cli src/funes.c src/mcp.c)
    target_include_directories(funes_cli PRIVATE "${KC_EMBDEX_DIR}/lib/parson")
    set_target_properties(funes_cli PROPERTIES
        OUTPUT_NAME funes BUILD_WITH_INSTALL_RPATH ON INSTALL_RPATH "${KC_RPATH}")
    target_link_libraries(funes_cli PRIVATE funes_static m)
    list(APPEND KC_PACKAGE_FILES "funes${CMAKE_EXECUTABLE_SUFFIX}")
    if(WIN32)
        target_link_options(funes_cli PRIVATE -municode)
        list(APPEND KC_PACKAGE_FILES libfunes.dll.a)
    endif()

    list(APPEND KC_COMPONENTS funes_shared funes_cli)
endif()

foreach(component IN LISTS KC_COMPONENTS)
    target_include_directories(${component} PRIVATE src "${KC_EMBDEX_DIR}/src" "${KC_LIBEMB_DIR}/src"
        "${KC_EMBDEX_DIR}/lib/kaisarcode/libhnsw.c/src")
    target_compile_options(${component} PRIVATE -O2 -Wall -Wextra -Werror)
    if(CMAKE_SYSTEM_NAME STREQUAL "iOS")
        target_compile_options(${component} PRIVATE -Wno-unused-command-line-argument)
    endif()
    target_compile_definitions(${component}
        PRIVATE "KC_FUNES_VERSION=\"${KC_VERSION}\""
        "KC_FUNES_EMB_REF=\"${KC_LIBEMB_REF}\""
        "KC_FUNES_EMB_VERSION=\"${KC_LIBEMB_VERSION}\"")
endforeach()

list(JOIN KC_PACKAGE_FILES "\n" KC_PACKAGE_LIST)
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/package.files"
    CONTENT "${KC_PACKAGE_LIST}\n")
