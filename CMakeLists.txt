cmake_minimum_required(VERSION 3.20)
project(TuxClicker VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

find_package(Qt6 6.4 REQUIRED COMPONENTS Widgets Concurrent Network)
find_package(hidapi CONFIG QUIET)
if(TARGET hidapi::hidraw AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    set(HID_TARGET hidapi::hidraw)
elseif(TARGET hidapi::hidapi)
    set(HID_TARGET hidapi::hidapi)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(HIDAPI REQUIRED IMPORTED_TARGET hidapi-hidraw)
    set(HID_TARGET PkgConfig::HIDAPI)
endif()

add_library(mouse_backends STATIC
    src/device.cpp src/device.h src/rapoo.cpp src/rapoo.h
    src/usb_mice.cpp src/usb_mice.h src/razer.cpp src/clicksync.cpp src/logitech.cpp)
target_include_directories(mouse_backends PUBLIC src)
target_link_libraries(mouse_backends PUBLIC Qt6::Core ${HID_TARGET})

add_executable(tuxclicker WIN32
    src/main.cpp src/window.cpp src/window.h
    src/binding_dialog.cpp src/binding_dialog.h
    assets/resources.qrc)
target_link_libraries(tuxclicker PRIVATE Qt6::Widgets Qt6::Concurrent Qt6::Network mouse_backends)
if(MSVC)
    target_compile_options(tuxclicker PRIVATE /W4)
    target_compile_options(mouse_backends PRIVATE /W4)
else()
    target_compile_options(tuxclicker PRIVATE -Wall -Wextra -Wpedantic)
    target_compile_options(mouse_backends PRIVATE -Wall -Wextra -Wpedantic)
endif()

include(GNUInstallDirs)
install(TARGETS tuxclicker RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    install(FILES packaging/tuxclicker.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES assets/tuxclicker-tray.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/128x128/apps RENAME tuxclicker.png)
endif()

include(CTest)
if(BUILD_TESTING AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(rapoo_protocol_test tests/rapoo_protocol.cpp)
    target_link_libraries(rapoo_protocol_test PRIVATE mouse_backends)
    add_test(NAME rapoo_protocol COMMAND rapoo_protocol_test)
    add_executable(usb_protocol_test tests/usb_protocol.cpp assets/resources.qrc)
    target_link_libraries(usb_protocol_test PRIVATE mouse_backends)
    add_test(NAME usb_protocol COMMAND usb_protocol_test)
endif()
