pkg_check_modules(WLROOTS REQUIRED IMPORTED_TARGET wlroots-0.20)
pkg_check_modules(WAYLAND_SERVER REQUIRED IMPORTED_TARGET wayland-server)
pkg_check_modules(PIXMAN REQUIRED IMPORTED_TARGET pixman-1)

set(LAYER_SHELL_XML "${CMAKE_SOURCE_DIR}/protocols/wlr-layer-shell-unstable-v1.xml")
set(LAYER_SHELL_SERVER_HDR "${CMAKE_CURRENT_BINARY_DIR}/wlr-layer-shell-unstable-v1-protocol.h")
add_custom_command(
    OUTPUT "${LAYER_SHELL_SERVER_HDR}"
    COMMAND "${WAYLAND_SCANNER}" server-header "${LAYER_SHELL_XML}" "${LAYER_SHELL_SERVER_HDR}"
    DEPENDS "${LAYER_SHELL_XML}"
    COMMENT "Generating Wayland server header for wlr-layer-shell-unstable-v1"
)

add_executable(lightwm-compositor
    main.cpp
    WlrCompat.hpp
    OutputPipeline.hpp
    OutputPipeline.cpp
    LayerShell.hpp
    LayerShell.cpp
    WorkspaceManager.hpp
    WorkspaceManager.cpp
    InputController.hpp
    InputController.cpp
    Server.hpp
    Server.cpp
    ../wm/LayoutEngine.cpp
    ../wm/IpcServer.cpp
    "${LAYER_SHELL_SERVER_HDR}"
)

target_compile_definitions(lightwm-compositor PRIVATE WLR_USE_UNSTABLE)
target_include_directories(lightwm-compositor PRIVATE "${CMAKE_CURRENT_BINARY_DIR}")

target_link_libraries(lightwm-compositor PRIVATE
    lightwm_core
    PkgConfig::WLROOTS
    PkgConfig::WAYLAND_SERVER
    PkgConfig::PIXMAN
    PkgConfig::XKBCOMMON
)

install(TARGETS lightwm-compositor DESTINATION bin)
