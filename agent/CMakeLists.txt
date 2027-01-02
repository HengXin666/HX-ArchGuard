# hx-archguard-agent: session agent for polkit approvals and home-guard cards (Qt 6 QML + HxUi)
cmake_minimum_required(VERSION 3.21)
project(hx-archguard-agent VERSION 0.3.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

option(HXAG_APP "build the agent itself (off: core library and tests only)" ON)
find_package(Qt6 6.8 REQUIRED COMPONENTS Core)
qt_standard_project_setup(REQUIRES 6.8)

# Core logic without GUI: risk rules, approvals, controller, home-guard decisions. Tests link it.
add_library(hxag_core STATIC
	src/core/shlex.cpp src/core/shlex.h
	src/core/toml_lite.cpp src/core/toml_lite.h
	src/core/request.cpp src/core/request.h
	src/core/realpath.cpp src/core/realpath.h
	src/core/risk.cpp src/core/risk.h
	src/core/trust.cpp src/core/trust.h
	src/core/procinfo.cpp src/core/procinfo.h
	src/core/proctree.cpp src/core/proctree.h
	src/core/appindex.cpp src/core/appindex.h
	src/core/requester.cpp src/core/requester.h
	src/core/approvals.cpp src/core/approvals.h
	src/core/controller_types.h src/core/controller_p.h
	src/core/controller.cpp src/core/controller.h
	src/core/controller_session.cpp
	src/core/secret_store.cpp src/core/secret_store.h
	src/core/card_model.cpp src/core/card_model.h
	src/core/polkit_cards.cpp src/core/polkit_cards.h
	src/core/island_feed.cpp src/core/island_feed.h
	src/core/guard_logic.cpp src/core/guard_logic.h
	src/core/guard_backend.h
	src/core/home_guard.cpp src/core/home_guard.h
	src/core/mock_guard.cpp src/core/mock_guard.h
	src/core/fakes.cpp src/core/fakes.h
	src/core/log.cpp src/core/log.h
	rules.qrc
)
target_include_directories(hxag_core PUBLIC src)
target_link_libraries(hxag_core PUBLIC Qt6::Core)
target_compile_options(hxag_core PRIVATE -Wall -Wextra)

if(HXAG_APP)
find_package(Qt6 6.8 REQUIRED COMPONENTS Gui Widgets DBus Qml Quick QuickControls2)
find_package(PolkitQt6-1 REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(GIO REQUIRED IMPORTED_TARGET gio-2.0)

# HX-UI-Qt is the only component source; local checkout: -DFETCHCONTENT_SOURCE_DIR_HXUIQT=/path/to/HX-UI-Qt
include(FetchContent)
# TODO(pin): feat/modern-ui (HX-UI-Qt #60, release 0.25.0) until its tag exists; bump to the tag before merge
FetchContent_Declare(HxUiQt
	GIT_REPOSITORY https://github.com/HengXin666/HX-UI-Qt.git
	GIT_TAG        f9fa25518d250596bcd6c1f93836908fa0960f3a
	GIT_SHALLOW    FALSE)
FetchContent_MakeAvailable(HxUiQt)

qt_add_executable(hx-archguard-agent
	src/app/main.cpp
	src/app/agent_app.cpp src/app/agent_app.h
	src/app/screenshot.cpp src/app/screenshot.h
	src/app/mock_feed.cpp src/app/mock_feed.h
	src/sys/polkit_listener.cpp src/sys/polkit_listener.h
	src/sys/cancel_tap.cpp src/sys/cancel_tap.h
	src/sys/session_lookup.cpp src/sys/session_lookup.h
	src/sys/dbus_guard.cpp src/sys/dbus_guard.h
	src/sys/notice.cpp src/sys/notice.h
	src/sys/island_provider.cpp src/sys/island_provider.h
	src/sys/island_handoff.cpp src/sys/island_handoff.h
	src/ui/tray.cpp src/ui/tray.h
	src/ui/card_notices.cpp src/ui/card_notices.h
	src/ui/app_state.cpp src/ui/app_state.h
)
target_compile_options(hx-archguard-agent PRIVATE -Wall -Wextra)

file(GLOB HXAG_QML CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/qml/*.qml)
list(SORT HXAG_QML)
foreach(f ${HXAG_QML})
	get_filename_component(n ${f} NAME)
	set_source_files_properties(${f} PROPERTIES QT_RESOURCE_ALIAS ${n})
endforeach()
set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/qml/Materials.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# IMPORT_PATH lets qmllint and qmlcachegen resolve HxUi from the HX-UI-Qt build tree
qt_add_qml_module(hx-archguard-agent URI ArchGuard VERSION 1.0 QML_FILES ${HXAG_QML}
	IMPORT_PATH ${hxuiqt_BINARY_DIR}/qml)

target_link_libraries(hx-archguard-agent PRIVATE hxag_core Qt6::Gui Qt6::Widgets Qt6::DBus Qt6::Qml
	Qt6::Quick Qt6::QuickControls2 PolkitQt6-1::Agent PolkitQt6-1::Core PkgConfig::GIO)
# layer-shell (when layer-shell-qt is installed) comes with HxUi's NoticeHost
target_compile_definitions(hx-archguard-agent PRIVATE HXAG_VERSION="${PROJECT_VERSION}")
hxui_link(hx-archguard-agent)
# the mascot app icon, built in so the window icon works before (or without) the themed one being installed
qt_add_resources(hx-archguard-agent hxag_icon PREFIX /hx-archguard BASE ${CMAKE_CURRENT_SOURCE_DIR}/../data
	FILES ${CMAKE_CURRENT_SOURCE_DIR}/../data/hx-archguard.png)

install(TARGETS hx-archguard-agent RUNTIME DESTINATION .)
# the themed copy for desktop files (Icon=hx-archguard) and Wayland window icons; scripts/agent-install.sh puts it
# in ~/.local/share/icons, a packager sets HXAG_ICON_DIR (absolute, e.g. /usr/share/icons/hicolor/256x256/apps)
set(HXAG_ICON_DIR "share/icons/hicolor/256x256/apps" CACHE PATH "where install puts the hx-archguard.png app icon")
install(FILES ${CMAKE_CURRENT_SOURCE_DIR}/../data/hx-archguard.png DESTINATION ${HXAG_ICON_DIR})
endif()

option(HXAG_TESTS "build unit tests (ctest)" ON)
if(HXAG_TESTS)
	find_package(Qt6 6.8 REQUIRED COMPONENTS Test)
	enable_testing()
	foreach(t risk trust approvals controller controller_trust procinfo requester guard_logic home_guard card_model island_feed)
		add_executable(test_${t} tests/test_${t}.cpp)
		target_link_libraries(test_${t} PRIVATE hxag_core Qt6::Test)
		add_test(NAME ${t} COMMAND test_${t})
		set_tests_properties(${t} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HOME=${CMAKE_CURRENT_BINARY_DIR}/test-home;XDG_CONFIG_HOME=${CMAKE_CURRENT_BINARY_DIR}/test-home/.config")
	endforeach()
	if(HXAG_APP)
		# sys glue that needs only GIO, run against a private dbus-daemon
		add_executable(test_cancel_tap tests/test_cancel_tap.cpp src/sys/cancel_tap.cpp src/sys/cancel_tap.h)
		target_link_libraries(test_cancel_tap PRIVATE hxag_core Qt6::Test PkgConfig::GIO)
		add_test(NAME cancel_tap COMMAND test_cancel_tap)
		# the D-Bus backend against the fake daemon; skipped unless HXAG_FAKE_HOMED is set (scripts/homed-e2e.sh)
		add_executable(test_dbus_guard tests/test_dbus_guard.cpp src/sys/dbus_guard.cpp src/sys/dbus_guard.h)
		target_link_libraries(test_dbus_guard PRIVATE hxag_core Qt6::Test Qt6::DBus)
		add_test(NAME dbus_guard COMMAND test_dbus_guard)
		# the cards through HX-UI-Qt's NoticeHost and the island handoff (handoff inputs driven directly, no bus)
		add_executable(test_card_notices tests/test_card_notices.cpp src/ui/card_notices.cpp src/ui/card_notices.h
			src/sys/island_handoff.cpp src/sys/island_handoff.h src/sys/island_provider.cpp src/sys/island_provider.h)
		target_link_libraries(test_card_notices PRIVATE hxag_core Qt6::Test Qt6::DBus Qt6::Gui HxUi)
		add_test(NAME card_notices COMMAND test_card_notices)
		set_tests_properties(card_notices PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;DBUS_SESSION_BUS_ADDRESS=unix:path=/nonexistent")
	endif()
endif()
