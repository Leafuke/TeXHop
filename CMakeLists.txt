cmake_minimum_required(VERSION 4.4)
project(TeXHop VERSION 0.13.0 LANGUAGES C CXX RC)
include(CTest)
option(TEXHOP_ENABLE_INTERACTIVE_TESTS "Build manually launched Windows test tools" OFF)
option(TEXHOP_STORE "Build for Microsoft Store MSIX deployment" OFF)
option(TEXHOP_BUILD_EXAMPLE_CHECK "Check examples extracted from the generated website" OFF)
# The site reads this capability from the exact published commit.
set(TEXHOP_EXAMPLE_SCHEMA 1)

if(NOT WIN32 OR NOT CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" OR
   CMAKE_CXX_COMPILER_VERSION VERSION_LESS "19.52.37029" OR
   NOT CMAKE_SIZEOF_VOID_P EQUAL 8 OR NOT MSVC_CXX_ARCHITECTURE_ID STREQUAL "x64")
    message(FATAL_ERROR "TeXHop requires Windows x64 and MSVC 14.52 (cl 19.52.37029 or newer)")
endif()
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
include(cmake/Dependencies.cmake)

function(texhop_target name)
    set_target_properties(${name} PROPERTIES CXX_EXTENSIONS OFF CXX_STANDARD_REQUIRED ON)
    if(CMAKE_VERSION VERSION_LESS "4.5.1")
        # Older CMake maps CXX_STANDARD 23 to the rolling preview mode on MSVC.
        target_compile_options(${name} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/std:c++23>")
    else()
        set_property(TARGET ${name} PROPERTY CXX_STANDARD 23)
    endif()
    target_compile_definitions(${name} PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX
                               _WIN32_WINNT=0x0A00 WINVER=0x0A00)
    target_compile_options(${name} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/W4;/WX;/utf-8;/permissive-;/Zc:__cplusplus;/Gy;/Gw>")
    target_include_directories(${name} PRIVATE src resources tests)
    target_include_directories(${name} SYSTEM PRIVATE third_party/wil/include)
    get_target_property(kind ${name} TYPE)
    if(kind STREQUAL "EXECUTABLE")
        target_link_options(${name} PRIVATE /STACK:8388608 "$<$<CONFIG:Release>:/OPT:REF;/OPT:ICF>")
        target_sources(${name} PRIVATE "${script_dir}/scripts.rc")
        add_dependencies(${name} texhop_scripts)
    endif()
endfunction()

set(scripts_path "${CMAKE_CURRENT_SOURCE_DIR}")
# qjsc and the application link the same pinned qjs build. Keep generated
# bytecode separate per configuration and share it across all executables.
set(script_dir "${CMAKE_CURRENT_BINARY_DIR}/scripts/$<CONFIG>")
set(script_inputs third_party/js/katex.min.js third_party/js/markdown-it.umd.min.js
                  third_party/js/cdn.umd.js third_party/js/parse5.min.js
                  scripts/markdown.js scripts/katex.js)
set(script_outputs)
foreach(item IN LISTS script_inputs)
    get_filename_component(name "${item}" NAME)
    list(APPEND script_outputs "${script_dir}/${name}.bin")
    # Use short relative paths with qjsc, including in non-ASCII checkouts.
    add_custom_command(OUTPUT "${script_dir}/${name}.bin"
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${script_dir}"
        COMMAND "${CMAKE_COMMAND}" -E copy "${scripts_path}/${item}" "${script_dir}/${name}"
        COMMAND "${CMAKE_COMMAND}" -E chdir "${script_dir}"
                "$<TARGET_FILE:qjsc>" -b -C -s -s -o "${name}.bin" "${name}"
        DEPENDS qjsc "${scripts_path}/${item}" VERBATIM)
endforeach()
# Touch the RC input whenever any of its binary payloads changes. Visual
# Studio does not reliably track files named in RCDATA statements.
add_custom_command(OUTPUT "${script_dir}/scripts.rc"
    COMMAND "${CMAKE_COMMAND}" -E copy "${scripts_path}/resources/scripts.rc.in" "${script_dir}/scripts.rc"
    DEPENDS resources/scripts.rc.in ${script_outputs} VERBATIM)
add_custom_target(texhop_scripts DEPENDS "${script_dir}/scripts.rc")

# A change in embedded text must also invalidate the generated RC source.
set(document_hashes "")
foreach(item IN ITEMS LICENSE PRIVACY.md PRIVACY.en.md docs/user/THIRD_PARTY_NOTICES.md)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${scripts_path}/${item}")
    file(SHA256 "${scripts_path}/${item}" digest)
    string(APPEND document_hashes "${digest} ")
endforeach()
configure_file(resources/app.rc.in app.rc @ONLY)
configure_file(resources/app.manifest.in app.manifest @ONLY)
set(desktop_resources "${CMAKE_CURRENT_BINARY_DIR}/app.rc" "${CMAKE_CURRENT_BINARY_DIR}/app.manifest")

add_library(texhop_core STATIC
    src/core/converter.cpp src/core/inspection.cpp src/core/unicode.cpp src/core/resource.cpp
    src/core/validate.cpp src/core/omml/equation.cpp src/core/omml/document.cpp src/core/omml/presentation.cpp
    src/core/math/render.cpp src/core/math/office.cpp src/core/zip.cpp src/core/writer.cpp
    src/core/rich/dom.cpp src/core/rich/style.cpp src/core/rich/atom.cpp src/core/rich/shape.cpp
    src/core/rich/match.cpp src/core/rich/table.cpp
    src/core/rich/selection.cpp src/core/rich/layout.cpp src/core/rich/runs.cpp src/core/rich/walk.cpp
    src/core/markdown/source.cpp src/core/markdown/syntax.cpp src/core/markdown/blocks.cpp
    src/engine/markdown.cpp src/engine/delimiters.cpp src/engine/html.cpp
    src/engine/js_host.cpp src/engine/katex.cpp src/engine/document.cpp src/engine/quickjs_engine.cpp
    src/core/cf_html.cpp src/core/format_policy.cpp src/core/clipboard.cpp src/core/scheduler.cpp)
texhop_target(texhop_core)
target_link_libraries(texhop_core PRIVATE qjs xmllite shlwapi ole32)

if(BUILD_TESTING OR TEXHOP_BUILD_EXAMPLE_CHECK)
    add_executable(texhop_examples tests/integration/examples.cpp)
    texhop_target(texhop_examples)
    target_link_libraries(texhop_examples PRIVATE texhop_core)
    target_compile_definitions(texhop_examples PRIVATE TEXHOP_VERSION="${PROJECT_VERSION}")
endif()

add_library(texhop_windows STATIC src/win32/clipboard.cpp src/win32/reader_process.cpp src/app/reader_client.cpp
    src/app/worker.cpp src/app/preferences.cpp src/app/result.cpp
    src/app/diagnostics.cpp src/app/capture.cpp src/app/report_package.cpp)
texhop_target(texhop_windows)
target_compile_definitions(texhop_windows PRIVATE TEXHOP_VERSION="${PROJECT_VERSION}")
target_link_libraries(texhop_windows PUBLIC texhop_core PRIVATE user32 bcrypt advapi32 shell32 ole32 uuid)
if(TEXHOP_STORE)
    set(store_manifest "${CMAKE_CURRENT_SOURCE_DIR}/packaging/msix/AppxManifest.xml.in")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${store_manifest}")
    file(READ "${store_manifest}" manifest)
    string(REGEX MATCHALL "TaskId[ \t\r\n]*=[ \t\r\n]*[\"'][^\"']+[\"']" startup_ids "${manifest}")
    if(NOT startup_ids STREQUAL "TaskId=\"TexHopLogin\"")
        message(FATAL_ERROR "Expected exactly one TexHopLogin StartupTask in the Store manifest")
    endif()
    target_compile_definitions(texhop_windows PRIVATE "TEXHOP_STARTUP_TASK=L\"TexHopLogin\"")
    target_sources(texhop_windows PRIVATE src/app/store.cpp)
    target_compile_definitions(texhop_windows PUBLIC TEXHOP_STORE=1)
    target_link_libraries(texhop_windows PRIVATE windowsapp)
endif()

add_executable(TeXHop WIN32 src/app/tray.cpp src/app/theme.cpp src/app/details.cpp src/app/center.cpp src/app/export_dialog.cpp src/app/feedback.cpp src/app/settings.cpp ${desktop_resources})
texhop_target(TeXHop)
target_link_libraries(TeXHop PRIVATE texhop_windows shell32 user32 gdi32 comctl32 comdlg32 dwmapi uxtheme)
target_include_directories(TeXHop PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")

if(BUILD_TESTING)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${scripts_path}/tests/js/observe.js")
    file(SHA256 "${scripts_path}/tests/js/observe.js" observer_hash)
    configure_file(tests/integration/contract.rc.in contract.rc @ONLY)
    add_executable(texhop_contract tests/integration/contract.cpp "${CMAKE_CURRENT_BINARY_DIR}/contract.rc")
    texhop_target(texhop_contract)
    target_link_libraries(texhop_contract PRIVATE texhop_core qjs)

    add_executable(texhop_tests tests/main.cpp tests/unit/reader.cpp tests/unit/inspection.cpp tests/unit/diagnostics.cpp tests/unit/converter.cpp tests/unit/renderer.cpp tests/unit/markdown.cpp
        tests/unit/clipboard.cpp tests/unit/scheduler.cpp tests/unit/worker.cpp tests/unit/automatic.cpp tests/unit/preferences.cpp tests/unit/rich.cpp tests/unit/rich_model.cpp tests/unit/wps.cpp tests/fixtures.rc)
    texhop_target(texhop_tests)
    target_link_libraries(texhop_tests PRIVATE texhop_windows qjs)
    foreach(id B01 B02 B03 T01 T02 T03 T04 T05 T06 T07 T08 T09 T10 T11 T12 T13 T14 T15
               T16 T17 T18 T19 T20 T21 T22 T23 T24 T25 T26 T27 T28 T29 T30 T31 T32 T33 T34 T35 T36 T37 T38 T39 T40 T41 T42 T43 T44
               T45 T46 T47 T48 T49 T50 T51 T52 T53 T54 T55 T56 T57 T58 T59 T60 T61 T62 T63 T64 T65
               T66 T67 T68 T69 T70 T71 T72 T73 T74 T75 T76 T77 T78 T79 T80 T81 T82 T83 T84 T85 T86 T87 T88 T89 T90 T91 T92 T93 T94 T95 T96 T97 T98 T99 T100 T101 T102 T103 T104 T105 T106 T107
               T108 T109 T110 T111 T112 T113 T114 T115 T116 T117 T118 T119 T120 T121 T122 T123 T124 T125 T126 T127 T128 T129 T130 T131 T132 T133 T134 T135
               T136 T137 T138 T139 T140 T141 T142 T143 T144 T145
               T146 T147 T148 T149 T150 T151 T152 T153 T154 T155
               T156 T157 T158 T159 T160 T161 T162 T163 T164 T165 T166 T167 T168 T169 T170
               T171 T172 T173 T174 T175 T176 T177 T178 T179 T180 T181 T182 T183 T184 T185
               T186 T187 T188 T189 T190 T191 T192 T193 T194 T195 T196 T197 T198 T199 T200
               T201 T202 T203 T204 T205 T206 T207 T208 T209 T210 T211 T212 T213 T214 T215 T216
               T217 T218 T219 T220 T221 T222 T223 T224 T225 T226 T227 T228
               T229 T230 T231 T232 T233 T234 T235 T236 T237 T238 T239 T240 T241 T242 T243
               T244 T245 T246 T247 T248 T249 T250 T251 T252 T253 T254 T255 T256 T257 T258 T259 T260 T261 T262 T263
               T264 T265 T266)
        add_test(NAME ${id} COMMAND texhop_tests ${id})
        set_tests_properties(${id} PROPERTIES TIMEOUT 60)
    endforeach()
    add_executable(texhop_bench tests/bench.cpp tests/fixtures.rc)
    texhop_target(texhop_bench)
    target_link_libraries(texhop_bench PRIVATE texhop_windows psapi user32)
endif()

if(TEXHOP_ENABLE_INTERACTIVE_TESTS)
    add_executable(texhop_settings_test tests/integration/settings_test.cpp src/app/theme.cpp src/app/settings.cpp src/app/details.cpp src/app/center.cpp src/app/export_dialog.cpp
        ${desktop_resources})
    texhop_target(texhop_settings_test)
    target_include_directories(texhop_settings_test PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(texhop_settings_test PRIVATE texhop_windows comctl32 comdlg32 gdi32 dwmapi uxtheme shell32)
    add_executable(texhop_office_probe tests/integration/office_probe.cpp tests/fixtures.rc)
    texhop_target(texhop_office_probe)
    target_link_libraries(texhop_office_probe PRIVATE texhop_core)
    foreach(tool IN ITEMS isolated_test selection_test live_test)
        add_executable(texhop_${tool} "tests/integration/${tool}.cpp" tests/fixtures.rc)
        texhop_target(texhop_${tool})
        target_link_libraries(texhop_${tool} PRIVATE texhop_windows user32)
    endforeach()
    target_sources(texhop_selection_test PRIVATE tests/integration/replay.cpp)
    target_link_libraries(texhop_selection_test PRIVATE qjs)
    target_compile_definitions(texhop_selection_test PRIVATE TEXHOP_VERSION="${PROJECT_VERSION}")
endif()

install(TARGETS TeXHop RUNTIME DESTINATION .)
install(FILES docs/user/README.md docs/user/README.en.md
              docs/user/CHANGELOG.md docs/user/CHANGELOG.en.md
              docs/user/THIRD_PARTY_NOTICES.md LICENSE PRIVACY.md PRIVACY.en.md DESTINATION .)
