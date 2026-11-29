pkg_check_modules(WLROOTS REQUIRED IMPORTED_TARGET wlroots-0.20)
pkg_check_modules(WAYLAND_SERVER REQUIRED IMPORTED_TARGET wayland-server)
pkg_check_modules(PIXMAN REQUIRED IMPORTED_TARGET pixman-1)
pkg_check_modules(GLESV2 REQUIRED IMPORTED_TARGET glesv2)
pkg_check_modules(EGL REQUIRED IMPORTED_TARGET egl)
pkg_check_modules(XCB REQUIRED IMPORTED_TARGET xcb)
pkg_check_modules(LIBUDEV REQUIRED IMPORTED_TARGET libudev)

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
    LayoutEngine.hpp
    LayoutEngine.cpp
    IpcServer.hpp
    IpcServer.cpp
    OutputPipeline.hpp
    OutputPipeline.cpp
    LayerShell.hpp
    LayerShell.cpp
    SessionLock.hpp
    SessionLock.cpp
    XWaylandBridge.hpp
    XWaylandBridge.cpp
    WorkspaceManager.hpp
    WorkspaceManager.cpp
    InputController.hpp
    InputController.cpp
    BlurPipeline.hpp
    BlurPipeline.cpp
    ShaderWatcher.hpp
    ShaderWatcher.cpp
    ShaderRenderer.hpp
    ShaderRenderer.cpp
    Server.hpp
    Server.cpp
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
    PkgConfig::LIBINPUT
    PkgConfig::LIBUDEV
    PkgConfig::XCB
    PkgConfig::GLESV2
    PkgConfig::EGL
)

add_custom_command(TARGET lightwm-compositor POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/shaders"
        "${CMAKE_CURRENT_BINARY_DIR}/shaders"
)

install(TARGETS lightwm-compositor DESTINATION bin)
install(DIRECTORY shaders DESTINATION share/lightwm)
