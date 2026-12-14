function(vxt_append_legal_section output_file title source_path)
    if(NOT EXISTS "${source_path}")
        message(FATAL_ERROR "Missing legal notice input: ${source_path}")
    endif()

    file(READ "${source_path}" section_text)
    file(APPEND "${output_file}" "\n===== ${title} =====\n\n${section_text}\n")
endfunction()

function(vxt_install_legal_bundle)
    cmake_parse_arguments(VXT "" "PRODUCT_NAME;SOURCE_URL" "" ${ARGN})
    if(NOT VXT_PRODUCT_NAME)
        message(FATAL_ERROR "vxt_install_legal_bundle requires PRODUCT_NAME")
    endif()
    if(NOT VXT_SOURCE_URL)
        message(FATAL_ERROR "vxt_install_legal_bundle requires SOURCE_URL")
    endif()

    if(DEFINED VCPKG_INSTALLED_DIR)
        set(vxt_vcpkg_installed_dir "${VCPKG_INSTALLED_DIR}")
    else()
        set(vxt_vcpkg_installed_dir "${CMAKE_BINARY_DIR}/vcpkg_installed")
    endif()
    set(vxt_vcpkg_triplet_dir "${vxt_vcpkg_installed_dir}/${VCPKG_TARGET_TRIPLET}")

    set(vxt_legal_dir "${CMAKE_CURRENT_BINARY_DIR}/VxTLegal")
    set(vxt_legal_file "${vxt_legal_dir}/LICENSES_AND_SOURCE.txt")
    file(MAKE_DIRECTORY "${vxt_legal_dir}")

    string(TOUPPER "${VXT_PRODUCT_NAME}" vxt_product_heading)
    file(WRITE "${vxt_legal_file}"
        "${vxt_product_heading}\n"
        "LICENSES AND SOURCE INFORMATION\n\n"
        "Source: ${VXT_SOURCE_URL}\n"
        "commonlib-shared (GPL-3.0): https://github.com/libxse/commonlib-shared/tree/def5f6c93db28d20307d8e55a62118fc1c4f0b6c\n"
    )

    vxt_append_legal_section("${vxt_legal_file}" "${VXT_PRODUCT_NAME} license notice" "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE")
    vxt_append_legal_section("${vxt_legal_file}" "GNU General Public License version 3" "${CMAKE_CURRENT_SOURCE_DIR}/COPYING")
    vxt_append_legal_section("${vxt_legal_file}" "CommonLibSSE-NG exceptions" "${CMAKE_CURRENT_SOURCE_DIR}/lib/commonlibsse-ng/EXCEPTIONS.md")
    set(vxt_commonlib_mit_license "${CMAKE_CURRENT_SOURCE_DIR}/lib/commonlibsse-ng/licenses/LICENSE-MIT.txt")
    if(NOT EXISTS "${vxt_commonlib_mit_license}")
        set(vxt_commonlib_mit_license "${CMAKE_CURRENT_SOURCE_DIR}/lib/commonlibsse-ng/licenses/LICENSE-MIT")
    endif()
    vxt_append_legal_section("${vxt_legal_file}" "CommonLibSSE-NG original MIT license" "${vxt_commonlib_mit_license}")
    vxt_append_legal_section("${vxt_legal_file}" "MinHook and Hacker Disassembler Engine license notices" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/licenses/MinHook-HDE-LICENSE.txt")
    vxt_append_legal_section("${vxt_legal_file}" "SKSE Menu Framework GPL-3.0" "${CMAKE_CURRENT_SOURCE_DIR}/lib/skse-menu-framework/LICENSE")
    vxt_append_legal_section("${vxt_legal_file}" "SKSE Menu Framework third-party notices" "${CMAKE_CURRENT_SOURCE_DIR}/lib/skse-menu-framework/THIRD_PARTY_NOTICES.md")
    vxt_append_legal_section("${vxt_legal_file}" "PhotoMode MIT license" "${CMAKE_CURRENT_SOURCE_DIR}/lib/skse-menu-framework/Third Party/PhotoMode-MIT.LICENSE.md")
    vxt_append_legal_section("${vxt_legal_file}" "DialogueHistory MIT license" "${CMAKE_CURRENT_SOURCE_DIR}/lib/skse-menu-framework/Third Party/DialogueHistory-MIT.LICENSE.md")
    vxt_append_legal_section("${vxt_legal_file}" "Mod Function Menu MIT license" "${CMAKE_CURRENT_SOURCE_DIR}/lib/skse-menu-framework/Third Party/Mod Function Menu-MIT.LICENSE.md")

    foreach(vxt_package IN ITEMS directxmath directxtk rapidcsv spdlog tomlplusplus)
        vxt_append_legal_section(
            "${vxt_legal_file}"
            "${vxt_package} license notices"
            "${vxt_vcpkg_triplet_dir}/share/${vxt_package}/copyright"
        )
    endforeach()

    install(FILES "${vxt_legal_file}" DESTINATION "Docs/VxT/${VXT_PRODUCT_NAME}")
endfunction()
