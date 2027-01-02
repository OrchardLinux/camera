cmake_minimum_required(VERSION 3.21)
project(omacam VERSION 0.1.2 DESCRIPTION "Camera for Omarchy A" LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
include(GNUInstallDirs)

option(OMACAM_BUILD_APP "Build the app (needs Qt Quick and Linux V4L2)" ON)
option(OMACAM_BUILD_TESTS "Build the unit tests" ON)

find_package(Qt6 6.5 REQUIRED COMPONENTS Core Gui)
find_package(ZXing 3 REQUIRED) # QR codes
qt_standard_project_setup(REQUIRES 6.5)
add_compile_definitions(QT_NO_KEYWORDS)

# What needs no camera and no window: which node is which camera, the modes,
# photo names, the frame-to-picture conversion and QR codes.
add_library(omacam_core STATIC
    src/core/cameras.cpp src/core/cameras.h
    src/core/orientation.cpp src/core/orientation.h
    src/core/photos.cpp src/core/photos.h
    src/core/qr.cpp src/core/qr.h
)
target_include_directories(omacam_core PUBLIC src)
target_link_libraries(omacam_core PUBLIC Qt6::Core Qt6::Gui PRIVATE ZXing::ZXing)

if(OMACAM_BUILD_APP)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Quick DBus GuiPrivate)
    add_library(omacam_wifi STATIC src/wifijoin.cpp src/wifijoin.h)
    target_link_libraries(omacam_wifi PUBLIC omacam_core Qt6::DBus)
    find_program(QSB_EXECUTABLE NAMES qsb HINTS /usr/lib/qt6/bin /usr/bin REQUIRED)
    file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/shaders")
    set(OMACAM_QSB_FILES)
    foreach(shader nv12.vert nv12.frag)
        set(src "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}")
        set(dst "${CMAKE_CURRENT_BINARY_DIR}/shaders/${shader}.qsb")
        add_custom_command(
            OUTPUT "${dst}"
            COMMAND "${QSB_EXECUTABLE}" --glsl "100es,300es,120,150,330" --hlsl 50 --msl 12 -o "${dst}" "${src}"
            DEPENDS "${src}"
            COMMENT "Baking shader ${shader}"
        )
        list(APPEND OMACAM_QSB_FILES "${dst}")
    endforeach()
    qt_add_executable(omacam
        src/main.cpp
        src/actions.cpp src/actions.h
        src/controller.cpp src/controller.h
        src/frameitem.cpp src/frameitem.h
        src/sleepguard.cpp src/sleepguard.h
        src/theme.cpp src/theme.h
        src/worker.cpp src/worker.h
    )
    qt_add_resources(omacam "omacam_shaders"
        PREFIX "/omacam/shaders"
        BASE "${CMAKE_CURRENT_BINARY_DIR}/shaders"
        FILES ${OMACAM_QSB_FILES}
    )
    qt_add_qml_module(omacam
        URI Omacam
        VERSION 1.0
        # Not build/Omacam: on a case-insensitive disk that is the program.
        OUTPUT_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/qml/Omacam
        QML_FILES qml/Main.qml
    )
    target_compile_definitions(omacam PRIVATE OMACAM_VERSION="${PROJECT_VERSION}")
    target_link_libraries(omacam PRIVATE omacam_core omacam_wifi Qt6::Gui Qt6::GuiPrivate Qt6::Quick Qt6::DBus)

    install(TARGETS omacam RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES data/org.orchardlinux.camera.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
    install(FILES data/org.orchardlinux.camera.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
endif()

if(OMACAM_BUILD_TESTS)
    enable_testing()
    find_package(Qt6 6.5 REQUIRED COMPONENTS Test)
    foreach(name cameras photos convert orientation qr)
        qt_add_executable(tst_${name} tests/tst_${name}.cpp)
        target_link_libraries(tst_${name} PRIVATE omacam_core Qt6::Test)
        add_test(NAME ${name} COMMAND tst_${name})
        set_tests_properties(${name} PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()
    if(OMACAM_BUILD_APP)
        qt_add_executable(tst_wifijoin tests/tst_wifijoin.cpp)
        target_link_libraries(tst_wifijoin PRIVATE omacam_wifi Qt6::Test)
        add_test(NAME wifijoin COMMAND tst_wifijoin)
        set_tests_properties(wifijoin PROPERTIES TIMEOUT 60)
        qt_add_executable(tst_controller tests/tst_controller.cpp
            src/controller.cpp src/controller.h
            src/frameitem.cpp src/frameitem.h
            src/sleepguard.cpp src/sleepguard.h
            src/worker.cpp src/worker.h
        )
        qt_add_resources(tst_controller "tst_controller_shaders"
            PREFIX "/omacam/shaders"
            BASE "${CMAKE_CURRENT_BINARY_DIR}/shaders"
            FILES ${OMACAM_QSB_FILES}
        )
        target_link_libraries(tst_controller PRIVATE omacam_wifi Qt6::Gui Qt6::GuiPrivate Qt6::Quick Qt6::DBus Qt6::Test)
        add_test(NAME controller COMMAND tst_controller)
        set_tests_properties(controller PROPERTIES TIMEOUT 60 ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()
endif()
