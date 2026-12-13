cmake_minimum_required(VERSION 3.24)

if(NOT DEFINED VCPKG_TARGET_TRIPLET)
    set(VCPKG_TARGET_TRIPLET "x64-windows-static-md" CACHE STRING "")
endif()

set(VXT_RELEASE_VERSION "" CACHE STRING "Release version")
set(VXT_PROJECT_VERSION "0.1.0")
if(VXT_RELEASE_VERSION)
    set(VXT_PROJECT_VERSION "${VXT_RELEASE_VERSION}")
endif()
project(VariousQuestTags VERSION "${VXT_PROJECT_VERSION}" LANGUAGES CXX RC)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(VXT_DEVELOPMENT_LOGGING "Enable development log verbosity" OFF)
if(DEFINED ENV{VXT_DEVELOPMENT_LOGGING})
    set(VXT_DEVELOPMENT_LOGGING "$ENV{VXT_DEVELOPMENT_LOGGING}" CACHE BOOL
        "Enable development log verbosity" FORCE)
endif()

option(VQT_OUTPUT_DIAGNOSTICS "Compile quest output diagnostics" OFF)
if(DEFINED ENV{VQT_OUTPUT_DIAGNOSTICS})
    set(VQT_OUTPUT_DIAGNOSTICS "$ENV{VQT_OUTPUT_DIAGNOSTICS}" CACHE BOOL
        "Compile quest output diagnostics" FORCE)
endif()

set(VQT_GIT_DEPENDS)
if(VQT_OUTPUT_DIAGNOSTICS)
    execute_process(
        COMMAND git rev-parse --short=12 HEAD
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE VQT_GIT_SHA
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(NOT VQT_GIT_SHA)
        set(VQT_GIT_SHA "unknown")
    endif()

    foreach(VQT_GIT_PATH IN ITEMS HEAD logs/HEAD)
        execute_process(
            COMMAND git rev-parse --path-format=absolute --git-path "${VQT_GIT_PATH}"
            WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
            RESULT_VARIABLE VQT_GIT_PATH_RESULT
            OUTPUT_VARIABLE VQT_GIT_PATH_ABSOLUTE
            OUTPUT_STRIP_TRAILING_WHITESPACE
            ERROR_QUIET
        )
        if(VQT_GIT_PATH_RESULT EQUAL 0 AND VQT_GIT_PATH_ABSOLUTE AND EXISTS "${VQT_GIT_PATH_ABSOLUTE}")
            list(APPEND VQT_GIT_DEPENDS "${VQT_GIT_PATH_ABSOLUTE}")
        endif()
    endforeach()
endif()

set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
set(COMMONLIB_PREBUILT_MULTICONFIG ON CACHE BOOL "" FORCE)
add_subdirectory(lib/commonlibsse-ng EXCLUDE_FROM_ALL)
if(NOT COMMAND add_commonlibsse_plugin)
    include(lib/commonlibsse-ng/cmake/CommonLibSSE.cmake)
endif()

find_package(tomlplusplus CONFIG REQUIRED)
find_program(POWERSHELL_EXECUTABLE NAMES pwsh powershell REQUIRED)

set(VXT_TAG_DECK_REPOSITORY_URL
    "https://github.com/RumCoy/VxT-Tag-Deck.git" CACHE STRING "")
set(VXT_TAG_DECK_REF "main" CACHE STRING "")
set(VXT_TAG_DECK_SOURCE_DIR "" CACHE PATH "")

set(VQT_TAG_DECK_WORK_DIR "${CMAKE_CURRENT_BINARY_DIR}/VxTTagDeck")
set(VQT_TAG_DECK_PATH "${VQT_TAG_DECK_WORK_DIR}/TagDeck.toml")
set(VQT_OFFICIAL_TAG_DECK_PATH "${VQT_TAG_DECK_WORK_DIR}/TagDeck_OfficialPlugins.toml")
set(VQT_TAG_ALIASES_PATH "${VQT_TAG_DECK_WORK_DIR}/TagAliases.toml")
set(VQT_TAG_DECK_SHA_PATH "${VQT_TAG_DECK_WORK_DIR}/TagDeck.sha")
set(VQT_TAG_DECK_SHA_HEADER_PATH "${VQT_TAG_DECK_WORK_DIR}/VxTTagDeckVersion.h")
set(VQT_TAG_DECK_REFRESH_SCRIPT_PATH
    "${CMAKE_CURRENT_SOURCE_DIR}/scripts/Refresh-VxTTagDeck.ps1")

set(VQT_TAG_DECK_REFRESH_COMMAND
    "${POWERSHELL_EXECUTABLE}"
    -NoProfile
    -ExecutionPolicy Bypass
    -File "${VQT_TAG_DECK_REFRESH_SCRIPT_PATH}"
    -RepositoryUrl "${VXT_TAG_DECK_REPOSITORY_URL}"
    -Ref "${VXT_TAG_DECK_REF}"
    -WorkDir "${VQT_TAG_DECK_WORK_DIR}"
    -ShaHeaderPath "${VQT_TAG_DECK_SHA_HEADER_PATH}"
    -ShaPath "${VQT_TAG_DECK_SHA_PATH}"
)
if(VXT_TAG_DECK_SOURCE_DIR)
    list(APPEND VQT_TAG_DECK_REFRESH_COMMAND
        -SourceDir "${VXT_TAG_DECK_SOURCE_DIR}")
endif()

add_custom_target(vxt_tag_deck_refresh ALL
    COMMAND ${VQT_TAG_DECK_REFRESH_COMMAND}
    BYPRODUCTS
        "${VQT_TAG_DECK_PATH}"
        "${VQT_OFFICIAL_TAG_DECK_PATH}"
        "${VQT_TAG_ALIASES_PATH}"
        "${VQT_TAG_DECK_SHA_PATH}"
        "${VQT_TAG_DECK_SHA_HEADER_PATH}"
    COMMENT "Refreshing VxT Tag Deck (${VXT_TAG_DECK_REF})"
    VERBATIM
)

set(VQT_RESOURCE_HEADER_PATH "${CMAKE_CURRENT_SOURCE_DIR}/src/Resource.h")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${VQT_TAG_DECK_REFRESH_SCRIPT_PATH}"
    ${VQT_GIT_DEPENDS}
)

configure_file(
    src/VariousQuestTags.rc.in
    "${CMAKE_CURRENT_BINARY_DIR}/VariousQuestTags.rc"
    @ONLY
)
set_source_files_properties(
    "${CMAKE_CURRENT_BINARY_DIR}/VariousQuestTags.rc"
    PROPERTIES OBJECT_DEPENDS "${VQT_TAG_DECK_PATH};${VQT_OFFICIAL_TAG_DECK_PATH}"
)

add_commonlibsse_plugin(${PROJECT_NAME}
    NAME "VariousQuestTags"
    AUTHOR "RumCoy"
    SOURCES
        src/main.cpp
        src/PCH.h
        src/Config.cpp
        src/Config.h
        src/TomlConfig.cpp
        src/ConfigFile.h
        src/TagDeck.cpp
        src/TagDeck.h
        src/VxTResource.h
        src/Menu.cpp
        src/Menu.h
        src/EmbeddedData.cpp
        src/EmbeddedData.h
        src/Resource.h
        src/FormOrigin.cpp
        src/FormOrigin.h
        src/JournalMenuHook.cpp
        src/JournalMenuHook.h
        src/QuestProcessor.cpp
        src/QuestProcessor.h
        src/TagText.h
        "${CMAKE_CURRENT_BINARY_DIR}/VariousQuestTags.rc"
)
add_dependencies(${PROJECT_NAME} vxt_tag_deck_refresh)

target_link_libraries(${PROJECT_NAME} PRIVATE tomlplusplus::tomlplusplus)

if(VXT_DEVELOPMENT_LOGGING)
    target_compile_definitions(${PROJECT_NAME} PRIVATE VXT_DEVELOPMENT_LOGGING=1)
endif()

if(VQT_OUTPUT_DIAGNOSTICS)
    target_sources(${PROJECT_NAME} PRIVATE
        src/QuestDiagnostics.cpp
        src/QuestDiagnostics.h
    )
    target_compile_definitions(${PROJECT_NAME} PRIVATE
        VQT_OUTPUT_DIAGNOSTICS=1
        VQT_GIT_SHA="${VQT_GIT_SHA}"
    )
endif()

set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME "VariousQuestTags")
target_include_directories(${PROJECT_NAME} PRIVATE
    "${VQT_TAG_DECK_WORK_DIR}"
)
target_include_directories(${PROJECT_NAME} SYSTEM PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/lib/skse-menu-framework/resources"
)
target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)

option(VQT_PRECOMPILE_HEADERS "Use precompiled headers" ON)
if(VQT_PRECOMPILE_HEADERS)
    target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)
elseif(MSVC)
    set(VQT_COMMONLIB_PLUGIN_SOURCE "${CMAKE_CURRENT_BINARY_DIR}/__${PROJECT_NAME}Plugin.cpp")
    set_property(SOURCE "${VQT_COMMONLIB_PLUGIN_SOURCE}" APPEND PROPERTY
        COMPILE_OPTIONS "/FI${CMAKE_CURRENT_SOURCE_DIR}/src/PCH.h")
endif()

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE /W4 /permissive- /EHsc /utf-8)
endif()

install(TARGETS ${PROJECT_NAME}
    RUNTIME DESTINATION "SKSE/Plugins"
    LIBRARY DESTINATION "SKSE/Plugins"
)
install(FILES
    resources/VariousQuestTags_UserConfig.toml
    resources/VxT_TagDeck_DynamicExampleVQT.toml
    DESTINATION "SKSE/Plugins"
)

include(cmake/VxTLegal.cmake)
vxt_install_legal_bundle(
    PRODUCT_NAME "Various Quest Tags"
    SOURCE_URL "https://github.com/RumCoy/Various-Quest-Tags"
)
