cmake_minimum_required(VERSION 3.20)

project(HomecDb LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "Homec.Db currently uses the Dear ImGui Win32 + DX11 backend and requires Windows.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(IMGUI_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../Homec.TerrainEditor/ThirdParty/imgui")
set(HOMEC_ENGINE_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/../Homec.Engine/include")

if(NOT EXISTS "${IMGUI_DIR}/imgui.h")
    message(FATAL_ERROR "Dear ImGui sources were not found at: ${IMGUI_DIR}")
endif()

if(NOT EXISTS "${HOMEC_ENGINE_INCLUDE}/nlohmann/json.hpp")
    message(FATAL_ERROR "nlohmann/json.hpp was not found under: ${HOMEC_ENGINE_INCLUDE}")
endif()

set(HOMEC_DB_SOURCES
    src/main.cpp
    src/Database/PostgreSqlClient.cpp
    src/Database/PostgreSqlConnection.cpp
    src/Database/DatabaseSchemaReader.cpp
    src/Database/SqlScriptRunner.cpp
    src/Database/TableDataService.cpp
    src/Diagnostics/DbLog.cpp
    src/UI/MainWindow.cpp
    src/UI/TableBrowserPanel.cpp
    src/UI/ScriptRunnerPanel.cpp
)

set(HOMEC_DB_HEADERS
    src/Database/PostgreSqlConnection.h
    src/Database/PostgreSqlClient.h
    src/Database/DatabaseSchemaReader.h
    src/Database/SqlScriptRunner.h
    src/Database/TableDataService.h
    src/Diagnostics/DbLog.h
    src/Models/DbCellValue.h
    src/Models/DbColumnInfo.h
    src/Models/DbTableInfo.h
    src/Models/DbTableRows.h
    src/Models/SqlScriptInfo.h
    src/UI/MainWindow.h
    src/UI/TableBrowserPanel.h
    src/UI/ScriptRunnerPanel.h
)

set(IMGUI_SOURCES
    "${IMGUI_DIR}/imgui.cpp"
    "${IMGUI_DIR}/imgui_draw.cpp"
    "${IMGUI_DIR}/imgui_tables.cpp"
    "${IMGUI_DIR}/imgui_widgets.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_win32.cpp"
    "${IMGUI_DIR}/backends/imgui_impl_dx11.cpp"
)

add_executable(Homec.Db WIN32
    ${HOMEC_DB_SOURCES}
    ${HOMEC_DB_HEADERS}
    ${IMGUI_SOURCES}
)

target_include_directories(Homec.Db PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/src"
    "${IMGUI_DIR}"
    "${IMGUI_DIR}/backends"
    "${HOMEC_ENGINE_INCLUDE}"
)

target_compile_definitions(Homec.Db PRIVATE
    WIN32_LEAN_AND_MEAN
    NOMINMAX
)

if(MSVC)
    target_compile_options(Homec.Db PRIVATE /utf-8 /W4)
endif()

target_link_libraries(Homec.Db PRIVATE
    d3d11
    dxgi
)

set_property(TARGET Homec.Db PROPERTY
    VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
)

add_custom_command(TARGET Homec.Db POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/config.json"
        "$<TARGET_FILE_DIR:Homec.Db>/config.json"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/appsettings.json"
        "$<TARGET_FILE_DIR:Homec.Db>/appsettings.json"
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/Scripts"
        "$<TARGET_FILE_DIR:Homec.Db>/Scripts"
)
