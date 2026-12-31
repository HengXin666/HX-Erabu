# HX-UI-Qt pinned by tag. It lives next to HX-Erabu under the same GitHub owner: the URL comes from this repo's
# origin, so no owner name is written here. CI passes -DHXUI_GIT; a local checkout: -DFETCHCONTENT_SOURCE_DIR_HXUIQT=...
# erabucore links HxUi::UpdateCore (StateFile); without the app (fuzz) only that library is built.
# Qt is found here, before HX-UI-Qt, so its targets are not defined twice
if(ERABU_BUILD_APP)
    find_package(Qt6 6.8 REQUIRED COMPONENTS Network Quick QuickControls2)
else()
    find_package(Qt6 6.8 REQUIRED COMPONENTS Network)
    set(HXUI_UPDATE_CORE_ONLY ON CACHE BOOL "" FORCE)
endif()

set(_hxui_default "")
find_package(Git QUIET)
if(GIT_FOUND)
    execute_process(COMMAND ${GIT_EXECUTABLE} remote get-url origin
        WORKING_DIRECTORY ${PROJECT_SOURCE_DIR}
        OUTPUT_VARIABLE _origin OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET RESULT_VARIABLE _rc)
    if(_rc EQUAL 0 AND _origin MATCHES "HX-Erabu")
        string(REPLACE "HX-Erabu" "HX-UI-Qt" _hxui_default "${_origin}")
    endif()
endif()
set(HXUI_GIT "${_hxui_default}" CACHE STRING "git URL of HX-UI-Qt (default: origin with HX-Erabu -> HX-UI-Qt)")
if(HXUI_GIT STREQUAL "" AND NOT FETCHCONTENT_SOURCE_DIR_HXUIQT)
    message(FATAL_ERROR "cannot derive the HX-UI-Qt URL from git origin; pass -DHXUI_GIT=<url>")
endif()

include(FetchContent)
FetchContent_Declare(HxUiQt
    GIT_REPOSITORY ${HXUI_GIT}
    GIT_TAG        v0.21.0
    GIT_SHALLOW    TRUE)
FetchContent_MakeAvailable(HxUiQt)
