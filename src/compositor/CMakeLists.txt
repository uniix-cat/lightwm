pkg_check_modules(WLROOTS REQUIRED IMPORTED_TARGET wlroots-0.20)
pkg_check_modules(WAYLAND_SERVER REQUIRED IMPORTED_TARGET wayland-server)
pkg_check_modules(PIXMAN REQUIRED IMPORTED_TARGET pixman-1)

add_executable(lightwm-compositor
    main.cpp
    WlrCompat.hpp
    OutputPipeline.hpp
    OutputPipeline.cpp
    InputController.hpp
    InputController.cpp
    Server.hpp
    Server.cpp
)

target_compile_definitions(lightwm-compositor PRIVATE WLR_USE_UNSTABLE)

target_link_libraries(lightwm-compositor PRIVATE
    lightwm_core
    PkgConfig::WLROOTS
    PkgConfig::WAYLAND_SERVER
    PkgConfig::PIXMAN
    PkgConfig::XKBCOMMON
)

install(TARGETS lightwm-compositor DESTINATION bin)
