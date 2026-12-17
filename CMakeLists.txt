cmake_minimum_required(VERSION 3.24)

# Single source of truth for Folder Gallery version (MAJOR.MINOR.PATCH)
project(FolderGallery
    VERSION 0.3.2
    DESCRIPTION "Folder Gallery - Photo, Video & Music Gallery"
    LANGUAGES CXX C
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(FG_BUILD_UI "Build Qt 6 QML desktop application and services layer" ON)
option(FG_BUILD_TESTS "Build Core Catch2 unit tests" ON)
option(FG_USE_VENDORED_SQLITE "Build SQLite3 from third_party amalgamation" ON)

if(MSVC)
    add_compile_options(/W4 /permissive- /utf-8 /EHsc)
    add_compile_definitions(_UNICODE UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
else()
    add_compile_options(-Wall -Wextra -Wpedantic)
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/core/include/fg/version.hpp.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/include/fg/version.hpp"
    @ONLY
)

if(FG_USE_VENDORED_SQLITE AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite/sqlite3.c")
    add_library(fg_sqlite3 STATIC
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite/sqlite3.c"
    )
    target_include_directories(fg_sqlite3 PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite"
    )
    target_compile_definitions(fg_sqlite3 PUBLIC
        SQLITE_THREADSAFE=1
        SQLITE_ENABLE_FTS5=1
        SQLITE_ENABLE_JSON1=1
        SQLITE_DEFAULT_MEMSTATUS=0
        SQLITE_OMIT_DEPRECATED=1
    )
    if(UNIX AND NOT APPLE)
        target_link_libraries(fg_sqlite3 PUBLIC pthread dl)
    endif()
    add_library(SQLite::SQLite3 ALIAS fg_sqlite3)
else()
    find_package(unofficial-sqlite3 CONFIG REQUIRED)
    add_library(SQLite::SQLite3 ALIAS unofficial::sqlite3::sqlite3)
endif()

# Core engine (pure C++20, zero Qt dependencies)
add_library(fg_core STATIC
    src/core/logging/logger.cpp
    src/core/db/database.cpp
    src/core/db/migrations.cpp
    src/core/db/media_repository.cpp
    src/core/indexer/thread_pool.cpp
    src/core/indexer/file_classifier.cpp
    src/core/indexer/library_manager.cpp
    src/core/indexer/indexer.cpp
    src/core/media/metadata_extractor.cpp
    src/core/media/hasher.cpp
    src/core/media/thumbnail_cache.cpp
    src/core/media/media_decoder.cpp
    src/core/media/thumbnail_pipeline.cpp
)

target_include_directories(fg_core
    PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src/core/include"
        "${CMAKE_CURRENT_BINARY_DIR}/generated/include"
)

target_link_libraries(fg_core
    PUBLIC
        SQLite::SQLite3
)

# Optional LGPL media decoder libraries (enabled automatically when installed via vcpkg)
find_package(FFMPEG QUIET)
if(FFMPEG_FOUND)
    target_compile_definitions(fg_core PRIVATE FG_HAS_FFMPEG=1)
    target_include_directories(fg_core PRIVATE ${FFMPEG_INCLUDE_DIRS})
    target_link_libraries(fg_core PRIVATE ${FFMPEG_LIBRARIES})
endif()

find_package(libheif CONFIG QUIET)
if(libheif_FOUND)
    target_compile_definitions(fg_core PRIVATE FG_HAS_LIBHEIF=1)
    target_link_libraries(fg_core PRIVATE heif)
endif()

find_package(libraw CONFIG QUIET)
if(libraw_FOUND)
    target_compile_definitions(fg_core PRIVATE FG_HAS_LIBRAW=1)
    target_link_libraries(fg_core PRIVATE libraw::raw)
endif()

find_package(TIFF QUIET)
if(TIFF_FOUND)
    target_compile_definitions(fg_core PRIVATE FG_HAS_LIBTIFF=1)
    target_link_libraries(fg_core PRIVATE TIFF::TIFF)
endif()

if(WIN32)
    target_sources(fg_core PRIVATE
        src/platform/win32/win32_file_watcher.cpp
        src/platform/win32/win32_drive_status.cpp
        src/platform/win32/win32_crash_handler.cpp
    )
    target_link_libraries(fg_core PRIVATE dbghelp shlwapi)
else()
    target_sources(fg_core PRIVATE
        src/platform/stub/posix_file_watcher.cpp
        src/platform/stub/posix_drive_status.cpp
        src/platform/stub/posix_crash_handler.cpp
    )
    if(UNIX)
        target_link_libraries(fg_core PUBLIC pthread)
    endif()
endif()

if(FG_BUILD_UI)
    find_package(Qt6 COMPONENTS Core Gui Quick QuickControls2 Qml Multimedia Concurrent Svg QUIET)
    if(Qt6_FOUND)
        set(CMAKE_AUTOMOC ON)
        set(CMAKE_AUTORCC ON)

        add_library(fg_services STATIC
            src/services/app_info.cpp
            src/services/folder_list_model.cpp
            src/services/gallery_list_model.cpp
            src/services/album_list_model.cpp
            src/services/thumbnail_image_provider.cpp
            src/services/settings_controller.cpp
            src/services/media_action_controller.cpp
            src/services/library_controller.cpp
        )
        target_include_directories(fg_services PUBLIC
            "${CMAKE_CURRENT_SOURCE_DIR}/src/services/include"
        )
        target_link_libraries(fg_services PUBLIC
            fg_core
            Qt6::Core
            Qt6::Gui
            Qt6::Qml
            Qt6::Quick
            Qt6::Multimedia
            Qt6::Svg
        )

        qt_add_executable(FolderGallery
            src/app/main.cpp
        )
        target_link_libraries(FolderGallery PRIVATE
            fg_services
            Qt6::QuickControls2
        )

        qt_add_qml_module(FolderGallery
            URI FolderGallery
            VERSION 1.0
            QML_FILES
                src/qml/Main.qml
                src/qml/components/EmptyLibraryView.qml
                src/qml/components/FoldersSheet.qml
                src/qml/components/AboutDialog.qml
                src/qml/components/SettingsDialog.qml
                src/qml/views/PicturesView.qml
                src/qml/views/AlbumsView.qml
                src/qml/views/CollectionsView.qml
                src/qml/views/MenuView.qml
                src/qml/views/PhotoViewer.qml
                src/qml/views/VideoPlayer.qml
        )

        if(WIN32)
            set_target_properties(FolderGallery PROPERTIES
                WIN32_EXECUTABLE TRUE
                OUTPUT_NAME "FolderGallery"
            )
        endif()
    else()
        message(STATUS "Qt6 not found - skipping fg_services and FolderGallery UI targets.")
    endif()
endif()

if(FG_BUILD_TESTS)
    enable_testing()
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/catch2/catch_amalgamated.cpp")
        add_library(fg_catch2 STATIC
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/catch2/catch_amalgamated.cpp"
        )
        target_include_directories(fg_catch2 PUBLIC
            "${CMAKE_CURRENT_SOURCE_DIR}/third_party/catch2"
        )
        add_library(Catch2::Catch2WithMain ALIAS fg_catch2)
    else()
        find_package(Catch2 3 CONFIG REQUIRED)
    endif()

    add_executable(fg_core_tests
        tests/test_database.cpp
        tests/test_library_manager.cpp
        tests/test_indexer_instant_startup.cpp
        tests/test_thread_pool_and_logging.cpp
        tests/test_phase2_3_media.cpp
    )
    target_link_libraries(fg_core_tests PRIVATE
        fg_core
        Catch2::Catch2WithMain
    )
    if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/catch2/catch_amalgamated.hpp")
        target_compile_definitions(fg_core_tests PRIVATE FG_USE_CATCH_AMALGAMATED=1)
    endif()

    add_test(NAME fg_core_tests COMMAND fg_core_tests)
endif()
