cmake_minimum_required(VERSION 3.20)
project(HomecLauncher VERSION 1.0.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)

find_package(Qt6 REQUIRED COMPONENTS Widgets Network)

set(SOURCES
    main.cpp
    MainWindow.cpp
    PatchManager.cpp
    DownloadManager.cpp
    HashUtils.cpp
    FantasyButton.cpp
    LauncherConfig.cpp
    SettingsDialog.cpp
    ServerStatus.cpp
    TrayManager.cpp
    NewsPanel.cpp
    LauncherLog.cpp
)

set(HEADERS
    MainWindow.h
    PatchManager.h
    DownloadManager.h
    HashUtils.h
    FantasyButton.h
    LauncherConfig.h
    SettingsDialog.h
    ServerStatus.h
    TrayManager.h
    NewsPanel.h
    LauncherLog.h
)

add_executable(${PROJECT_NAME} WIN32
    ${SOURCES}
    ${HEADERS}
)

target_link_libraries(${PROJECT_NAME} PRIVATE
    Qt6::Widgets
    Qt6::Network
)

# Copy assets beside the executable after build
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:${PROJECT_NAME}>/assets"
    COMMENT "Copying assets..."
)

