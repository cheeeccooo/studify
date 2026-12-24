cmake_minimum_required(VERSION 3.21)
project(Studify VERSION 1.1.0 LANGUAGES CXX C)
set(STUDIFY_VERSION_LABEL "V1.1 beta")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

# Il gioco finito va in build/<Config>/ (Release e Debug), qualunque sia la cartella di lavoro di CMake: su macOS
# Studify.app, su Windows Studify.exe, su Linux studify, ognuno con accanto (o dentro) tutto quello che gli serve.
# Le cartelle di lavoro di CMake stanno in build/cmake/<Config> (vedi build.sh, build.cmd).
set(STUDIFY_OUTPUT_DIR "${CMAKE_SOURCE_DIR}/build" CACHE PATH "Dove mettere l'app compilata (in una cartella per configurazione)")

# Dipendenze: di default vengono scaricate e compilate a versione fissa, uguale su ogni sistema.
# Con -DSTUDIFY_SYSTEM_DEPS=ON si usano quelle già installate (Homebrew, vcpkg, ...).
option(STUDIFY_SYSTEM_DEPS "Usa raylib e nlohmann_json installati nel sistema" OFF)

if(STUDIFY_SYSTEM_DEPS)
    find_package(nlohmann_json 3.11 REQUIRED)
    find_package(raylib 5.5 REQUIRED)
else()
    include(FetchContent)
    set(FETCHCONTENT_QUIET ON)

    FetchContent_Declare(json
        URL https://github.com/nlohmann/json/releases/download/v3.12.0/json.tar.xz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
    set(CUSTOMIZE_BUILD OFF CACHE BOOL "" FORCE)
    set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE) # su Linux basta X11 (anche sotto Wayland via XWayland)
    FetchContent_Declare(raylib
        URL https://github.com/raysan5/raylib/archive/refs/tags/6.0.tar.gz
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE)

    FetchContent_MakeAvailable(json raylib)
endif()

# PDFium (il motore PDF di Chrome, licenza BSD): binari precompilati a versione fissa, per mostrare i PDF nell'app.
set(STUDIFY_PDFIUM_VERSION "8066")
if(APPLE)
    if(CMAKE_OSX_ARCHITECTURES MATCHES "x86_64" AND CMAKE_OSX_ARCHITECTURES MATCHES "arm64") # il Setup: Apple e Intel insieme
        set(_pdfium_platform mac-univ)
    elseif(CMAKE_OSX_ARCHITECTURES MATCHES "x86_64" OR (NOT CMAKE_OSX_ARCHITECTURES AND CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "x86_64"))
        set(_pdfium_platform mac-x64)
    else()
        set(_pdfium_platform mac-arm64)
    endif()
elseif(WIN32)
    if(CMAKE_GENERATOR_PLATFORM MATCHES "ARM64" OR CMAKE_SYSTEM_PROCESSOR MATCHES "ARM64")
        set(_pdfium_platform win-arm64)
    else()
        set(_pdfium_platform win-x64)
    endif()
else()
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
        set(_pdfium_platform linux-arm64)
    else()
        set(_pdfium_platform linux-x64)
    endif()
endif()
include(FetchContent)
FetchContent_Declare(pdfium
    URL https://github.com/bblanchon/pdfium-binaries/releases/download/chromium%2F${STUDIFY_PDFIUM_VERSION}/pdfium-${_pdfium_platform}.tgz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR no-cmake-here) # solo download: il pacchetto porta il suo PDFiumConfig.cmake
FetchContent_MakeAvailable(pdfium)
set(PDFium_DIR ${pdfium_SOURCE_DIR})
find_package(PDFium REQUIRED)

# Formule LaTeX disegnate nell'app: MicroTeX (licenza MIT, i suoi font Computer Modern hanno le loro licenze in
# res/fonts) e tinyxml2 (zlib), sorgenti a versione fissa. Del MicroTeX si compila solo il nucleo: il disegno lo fa
# src/ui/math.cpp con raylib.
FetchContent_Declare(microtex
    URL https://github.com/NanoMichael/MicroTeX/archive/0e3707f6dafebb121d98b53c64364d16fefe481d.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR no-cmake-here) # il suo CMakeLists vuole tinyxml2 da pkg-config e compila gli esempi
set(tinyxml2_BUILD_TESTING OFF CACHE BOOL "" FORCE)
FetchContent_Declare(tinyxml2
    URL https://github.com/leethomason/tinyxml2/archive/refs/tags/10.0.0.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
FetchContent_MakeAvailable(microtex tinyxml2)
file(GLOB_RECURSE _microtex_sources CONFIGURE_DEPENDS
    ${microtex_SOURCE_DIR}/src/atom/*.cpp ${microtex_SOURCE_DIR}/src/box/*.cpp ${microtex_SOURCE_DIR}/src/core/*.cpp
    ${microtex_SOURCE_DIR}/src/fonts/*.cpp ${microtex_SOURCE_DIR}/src/utils/*.cpp ${microtex_SOURCE_DIR}/src/res/*.cpp)
add_library(microtex STATIC ${_microtex_sources} ${microtex_SOURCE_DIR}/src/latex.cpp ${microtex_SOURCE_DIR}/src/render.cpp)
target_include_directories(microtex SYSTEM PUBLIC ${microtex_SOURCE_DIR}/src)
target_link_libraries(microtex PRIVATE tinyxml2)
if(MSVC)
    target_compile_options(microtex PRIVATE /utf-8 /w)
else()
    target_compile_options(microtex PRIVATE -w)
endif()
set(STUDIFY_MICROTEX_RES ${microtex_SOURCE_DIR}/res)

# miniz (licenza MIT): gli zip per esportare e importare file di salvataggio e world (src/save/archive.cpp)
FetchContent_Declare(miniz
    URL https://github.com/richgel999/miniz/releases/download/3.0.2/miniz-3.0.2.zip
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR no-cmake-here) # la versione in un file solo: si compila qui
FetchContent_MakeAvailable(miniz)
add_library(miniz STATIC ${miniz_SOURCE_DIR}/miniz.c)

# Jolt Physics (licenza MIT): la fisica dei corpi rigidi nelle stanze 3D (urti, attrito, rotolamento, collisione continua).
# Senza i suoi test, esempi e flag globali; il runtime di MSVC come il resto del progetto
set(TARGET_UNIT_TESTS OFF CACHE BOOL "" FORCE)
set(TARGET_HELLO_WORLD OFF CACHE BOOL "" FORCE)
set(TARGET_PERFORMANCE_TEST OFF CACHE BOOL "" FORCE)
set(TARGET_SAMPLES OFF CACHE BOOL "" FORCE)
set(TARGET_VIEWER OFF CACHE BOOL "" FORCE)
set(ENABLE_ALL_WARNINGS OFF CACHE BOOL "" FORCE)
set(OVERRIDE_CXX_FLAGS OFF CACHE BOOL "" FORCE)
set(USE_STATIC_MSVC_RUNTIME_LIBRARY OFF CACHE BOOL "" FORCE)
set(INTERPROCEDURAL_OPTIMIZATION OFF CACHE BOOL "" FORCE)
set(DEBUG_RENDERER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(PROFILER_IN_DEBUG_AND_RELEASE OFF CACHE BOOL "" FORCE)
set(CPP_EXCEPTIONS_ENABLED ON CACHE BOOL "" FORCE)      # spente, Jolt toglierebbe le eccezioni anche al resto dell'app
set(CPP_RTTI_ENABLED ON CACHE BOOL "" FORCE)
set(FLOATING_POINT_EXCEPTIONS_ENABLED OFF CACHE BOOL "" FORCE)
foreach(_jolt_isa USE_AVX USE_AVX2 USE_AVX512 USE_LZCNT USE_TZCNT USE_F16C USE_FMADD) # SSE4.2: gira su ogni PC a 64 bit
    set(${_jolt_isa} OFF CACHE BOOL "" FORCE)
endforeach()
FetchContent_Declare(JoltPhysics
    URL https://github.com/jrouwe/JoltPhysics/archive/refs/tags/v5.3.0.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    SOURCE_SUBDIR Build)
FetchContent_MakeAvailable(JoltPhysics)
target_include_directories(miniz SYSTEM PUBLIC ${miniz_SOURCE_DIR})
if(MSVC)
    target_compile_options(miniz PRIVATE /w)
else()
    target_compile_options(miniz PRIVATE -w)
endif()

function(studify_warnings target)
    if(MSVC)
        # /utf-8: i sorgenti contengono testo italiano con accenti
        target_compile_options(${target} PRIVATE /W4 /utf-8 /permissive-)
        target_compile_definitions(${target} PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra)
    endif()
endfunction()

# Regole di gioco, world e salvataggi: nessuna dipendenza grafica, testabili da soli.
add_library(studify_core STATIC
    src/core/run.cpp
    src/core/profile.cpp
    src/core/items.cpp
    src/core/events.cpp
    src/core/inflation.cpp
    src/core/summary.cpp
    src/core/paths.cpp
    src/core/install.cpp
    src/world/world.cpp
    src/world/knowledge.cpp
    src/world/history.cpp
    src/save/save.cpp
    src/save/archive.cpp
    src/world/registry.cpp
    src/ai/common.cpp
    src/ai/process.cpp
    src/ai/agent.cpp
    src/ai/demiurge.cpp
    src/ai/demiurge_world.cpp
    src/ai/demiurge_update.cpp
    src/ai/forge.cpp
    src/ai/types.cpp
    src/ai/master.cpp
    src/ai/chat.cpp
)
target_include_directories(studify_core PUBLIC src)
find_package(Threads REQUIRED)
target_link_libraries(studify_core PUBLIC nlohmann_json::nlohmann_json Threads::Threads PRIVATE miniz)
studify_warnings(studify_core)

add_executable(studify
    src/ui/app.cpp
    src/ui/demo.cpp
    src/ui/platform.cpp
    src/ui/setup.cpp
    src/ui/screens_files.cpp
    src/ui/screens_menu.cpp
    src/ui/screens_world.cpp
    src/ui/screens_world_forms.cpp
    src/ui/screens_run.cpp
    src/ui/screens_room.cpp
    src/ui/screens_exam.cpp
    src/ui/screens_map.cpp
    src/ui/screens_quiz.cpp
    src/ui/screens_casino.cpp
    src/ui/screens_debug.cpp
    src/ui/screens_rates.cpp
    src/ui/screens_runs.cpp
    src/ui/screens_progress.cpp
    src/ui/screens_stats.cpp
    src/ui/screens_summary.cpp
    src/ui/screens_session.cpp
    src/ui/screens_master.cpp
    src/ui/screens_knowledge.cpp
    src/ui/screens_history.cpp
    src/ui/screens_chat.cpp
    src/ui/ui.cpp
    src/ui/volume.cpp
    src/ui/alarm.cpp
    src/ui/audio.cpp
    src/ui/charts.cpp
    src/ui/icons.cpp
    src/ui/preview3d.cpp
    src/ui/physics.cpp
    src/ui/particles3d.cpp
    src/ui/sand.cpp
    src/ui/liquid.cpp
    src/ui/awake.cpp
    src/ui/math.cpp
    src/ui/rich_text.cpp
    src/ui/sheets.cpp
    src/ui/pdf_view.cpp
    src/pdf/pdf.cpp
)
target_link_libraries(studify PRIVATE studify_core raylib pdfium microtex Jolt)
set_target_properties(studify PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${STUDIFY_OUTPUT_DIR}/$<CONFIG>")
if(APPLE)
    # Un'app vera, da trascinare in Applicazioni: eseguibile e PDFium in Contents/MacOS, risorse in Contents/Resources
    set_target_properties(studify PROPERTIES
        OUTPUT_NAME Studify
        MACOSX_BUNDLE ON
        MACOSX_BUNDLE_INFO_PLIST "${CMAKE_SOURCE_DIR}/cmake/Info.plist.in"
        MACOSX_BUNDLE_BUNDLE_NAME Studify
        MACOSX_BUNDLE_GUI_IDENTIFIER app.studify.Studify
        MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
        MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION}
        MACOSX_BUNDLE_ICON_FILE studify.icns)
    target_sources(studify PRIVATE icone/studify.icns)
    set_source_files_properties(icone/studify.icns PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
    set(_studify_resources "$<TARGET_BUNDLE_CONTENT_DIR:studify>/Resources")
elseif(WIN32)
    set_target_properties(studify PROPERTIES OUTPUT_NAME Studify)
    enable_language(RC)
    target_sources(studify PRIVATE icone/studify.rc)
    set(_studify_resources "$<TARGET_FILE_DIR:studify>")
else()
    set_target_properties(studify PROPERTIES BUILD_RPATH "$ORIGIN")
    set(_studify_resources "$<TARGET_FILE_DIR:studify>")
endif()
# Le risorse di sola lettura (data/, assets/, i font delle formule) vanno con l'app: così l'app funziona anche
# spostata altrove. Si ricopiano a ogni compilazione (meno di 3 MB), togliendo prima i file che non ci sono più.
add_custom_command(TARGET studify POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E rm -rf "${_studify_resources}/data" "${_studify_resources}/assets" "${_studify_resources}/microtex"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/data" "${_studify_resources}/data"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/assets" "${_studify_resources}/assets"
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${STUDIFY_MICROTEX_RES}" "${_studify_resources}/microtex"
    # L'icona, e le regole con cui il Setup di macOS e Linux installa i programmi che mancano
    COMMAND ${CMAKE_COMMAND} -E copy_if_different "${CMAKE_SOURCE_DIR}/icone/studify.png" "${CMAKE_SOURCE_DIR}/installer/programmi.sh" "${_studify_resources}"
    # La libreria di PDFium sta accanto all'eseguibile
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${PDFium_LIBRARY} $<TARGET_FILE_DIR:studify>
    VERBATIM)
if(APPLE)
    # PDFium si cerca accanto all'eseguibile; poi si firma tutto (firma locale, "ad hoc"): su Apple Silicon un
    # eseguibile modificato e non firmato non parte
    add_custom_command(TARGET studify POST_BUILD
        COMMAND install_name_tool -change ./libpdfium.dylib @executable_path/libpdfium.dylib $<TARGET_FILE:studify>
        COMMAND codesign --force --sign - "$<TARGET_FILE_DIR:studify>/libpdfium.dylib"
        COMMAND codesign --force --sign - "$<TARGET_BUNDLE_DIR:studify>"
        VERBATIM)
endif()
target_compile_definitions(studify PRIVATE STUDIFY_ROOT="${CMAKE_SOURCE_DIR}" STUDIFY_VERSION="${STUDIFY_VERSION_LABEL}"
                                         STUDIFY_NUMBER="${PROJECT_VERSION}"
                                         STUDIFY_MICROTEX_RES="${STUDIFY_MICROTEX_RES}")
studify_warnings(studify)
if(APPLE AND STUDIFY_SYSTEM_DEPS)
    target_link_libraries(studify PRIVATE "-framework Cocoa" "-framework IOKit" "-framework OpenGL")
endif()
if(APPLE)
    # Il computer non va in stop finché l'app è aperta (src/ui/awake.cpp)
    target_link_libraries(studify PRIVATE "-framework IOKit" "-framework CoreFoundation")
    # Il volume di sistema, per l'allarme (src/ui/volume.cpp)
    target_link_libraries(studify PRIVATE "-framework CoreAudio")
    # Le parti native (src/ui/macos.mm): il pannello per scegliere i file e lo schermo intero
    target_sources(studify PRIVATE src/ui/macos.mm)
    set_source_files_properties(src/ui/macos.mm PROPERTIES LANGUAGE CXX COMPILE_OPTIONS "-xobjective-c++;-fobjc-arc")
    target_link_libraries(studify PRIVATE "-framework Cocoa")
endif()
if(WIN32)
    target_link_libraries(studify PRIVATE ole32) # il volume di sistema (src/ui/volume.cpp)
    # Niente finestra di console dietro al gioco
    set_target_properties(studify PROPERTIES WIN32_EXECUTABLE ON)
    if(MSVC)
        target_link_options(studify PRIVATE /ENTRY:mainCRTStartup)
    endif()
endif()

# Il Demiurgo da terminale
add_executable(studify_demiurge tools/demiurge_cli.cpp)
target_link_libraries(studify_demiurge PRIVATE studify_core)
target_compile_definitions(studify_demiurge PRIVATE STUDIFY_ROOT="${CMAKE_SOURCE_DIR}")
studify_warnings(studify_demiurge)

enable_testing()
add_executable(test_core tests/test_core.cpp tests/test_ai.cpp)
target_link_libraries(test_core PRIVATE studify_core)
target_compile_definitions(test_core PRIVATE STUDIFY_ROOT="${CMAKE_SOURCE_DIR}")
studify_warnings(test_core)
add_test(NAME core COMMAND test_core)
