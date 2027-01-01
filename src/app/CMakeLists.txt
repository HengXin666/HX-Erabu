# hx-erabu: portal backend, picker UI (QML module HxErabu on HX-UI-Qt), hx-pick and bench
qt_add_executable(hx-erabu
    main.cpp
    Bench.cpp Bench.h
    CompressCli.cpp CompressCli.h
    DBusPlain.cpp DBusPlain.h
    EngineTask.cpp EngineTask.h
    ExtractUi.cpp ExtractUi.h
    ExtractCli.cpp ExtractCli.h
    ImageProviders.cpp ImageProviders.h
    PickCli.cpp PickCli.h
    PortalService.cpp PortalService.h
    SecretService.cpp SecretService.h
    Session.h
    Shooter.cpp Shooter.h
    Stats.cpp Stats.h
    Watchdog.cpp Watchdog.h
)

# qml/*.qml and the areas' components (qml/components/<area>/*.qml: list, toolbar, sidebar), all in the one
# HxErabu module by file name; ListStyle a singleton of looks only
file(GLOB_RECURSE ERABU_QML CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/qml/*.qml)
list(SORT ERABU_QML)
foreach(f ${ERABU_QML})
    file(RELATIVE_PATH n ${PROJECT_SOURCE_DIR}/qml ${f})
    set_source_files_properties(${f} PROPERTIES QT_RESOURCE_ALIAS ${n})
endforeach()
set_source_files_properties(${PROJECT_SOURCE_DIR}/qml/components/list/ListStyle.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
# Look: the theme object every component reads its colours and lengths from (qml/Look.qml)
set_source_files_properties(${PROJECT_SOURCE_DIR}/qml/Look.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)

qt_add_qml_module(hx-erabu
    URI HxErabu
    VERSION 1.0
    QML_FILES ${ERABU_QML}
    SOURCES Picker.cpp PickerFlow.cpp Picker.h Pane.h BrowseService.h FolderCompare.h TabsModel.cpp TabsModel.h PanesController.cpp PanesController.h FileActions.cpp FileActions.h ArchiveBrowser.cpp ArchiveBrowser.h
        ArchiveMenu.cpp ArchiveMenu.h ArchiveTasks.cpp ArchiveTasks.h Vault.cpp Vault.h CompressActions.cpp CompressActions.h
        ListOps.cpp ListOps.h ListStatus.cpp ListStatus.h
        PathBarModel.cpp PathBarModel.h SearchController.cpp SearchController.h PaneBarState.cpp PaneBarState.h
        PreviewController.cpp PreviewController.h PropertiesController.cpp PropertiesController.h
        SidebarModel.cpp SidebarModel.h Disks.cpp Disks.h NetMounts.cpp NetMounts.h
        LookMath.cpp LookMath.h
        Prefs.cpp Prefs.h SettingsModel.cpp SettingsModel.h Commands.cpp Commands.h PaletteModel.cpp PaletteModel.h
        HomeModel.cpp HomeModel.h SettingsLinks.cpp SettingsLinks.h
)

target_include_directories(hx-erabu PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_definitions(hx-erabu PRIVATE ERABU_VERSION="${PROJECT_VERSION}")
target_compile_options(hx-erabu PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra>)
target_link_libraries(hx-erabu PRIVATE Erabu::Core Qt6::Concurrent Qt6::DBus Qt6::Quick Qt6::QuickControls2)
hxui_link(hx-erabu)

include(GNUInstallDirs)
install(TARGETS hx-erabu RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES ${PROJECT_SOURCE_DIR}/packaging/hx-erabu.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES ${PROJECT_SOURCE_DIR}/packaging/hx-erabu.svg DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
foreach(size 48 128 256)
    install(FILES ${PROJECT_SOURCE_DIR}/packaging/icons/hx-erabu-${size}.png
            DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps RENAME hx-erabu.png)
endforeach()
# HX-UI-Qt's shared install / update / rollback script; setup.sh update takes it out of the new AppImage
install(PROGRAMS ${HXUI_APPIMAGE_INSTALL_SCRIPT} DESTINATION ${CMAKE_INSTALL_DATADIR}/hx)

if(ERABU_BUILD_TESTS)
    # PickCli filter parsing and the portal result marshalling, without the UI
    add_executable(tst_app tests/tst_app.cpp PickCli.cpp PickCli.h DBusPlain.cpp DBusPlain.h PortalService.cpp PortalService.h Session.h)
    target_include_directories(tst_app PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(tst_app PRIVATE Erabu::Core Qt6::DBus Qt6::Test)
    set_target_properties(tst_app PROPERTIES AUTOMOC ON)
    add_test(NAME tst_app COMMAND tst_app)

    # Picker's Pick and Browse roles (accept answers the portal vs opens the file), without QML
    add_executable(tst_browse tests/tst_browse.cpp Picker.cpp PickerFlow.cpp Picker.h Session.h
        Pane.h TabsModel.cpp TabsModel.h PanesController.cpp PanesController.h
        ArchiveBrowser.cpp ArchiveBrowser.h ArchiveTasks.cpp ArchiveTasks.h)
    target_include_directories(tst_browse PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(tst_browse PRIVATE Erabu::Core Qt6::Concurrent Qt6::DBus Qt6::Quick Qt6::Test)
    set_target_properties(tst_browse PROPERTIES AUTOMOC ON)
    add_test(NAME tst_browse COMMAND tst_browse)
    set_tests_properties(tst_browse PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    # the sidebar's model on a places file, a mount list and a gvfs folder of the test's own; qml/components/sidebar on
    # it offscreen (ERABU_SHOT_DIR=dir saves the sidebar in light and dark)
    add_executable(tst_sidebar tests/tst_sidebar.cpp SidebarModel.cpp SidebarModel.h Disks.cpp Disks.h NetMounts.cpp NetMounts.h
        ImageProviders.cpp ImageProviders.h)
    target_include_directories(tst_sidebar PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(tst_sidebar PRIVATE ERABU_QML_DIR="${PROJECT_SOURCE_DIR}/qml")
    target_link_libraries(tst_sidebar PRIVATE Erabu::Core Qt6::Concurrent Qt6::DBus Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test)
    hxui_link(tst_sidebar)
    set_target_properties(tst_sidebar PROPERTIES AUTOMOC ON)
    add_test(NAME tst_sidebar COMMAND tst_sidebar)
    set_tests_properties(tst_sidebar PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HXUI_REDUCED_MOTION=1" TIMEOUT 60)

    # the window's tabs and two sides without a listing (TabsModel, PanesController: Arke workspace/tabs.rs, sides.rs)
    add_executable(tst_panes tests/tst_panes.cpp TabsModel.cpp TabsModel.h PanesController.cpp PanesController.h)
    target_include_directories(tst_panes PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(tst_panes PRIVATE Qt6::Qml Qt6::Test)
    set_target_properties(tst_panes PROPERTIES AUTOMOC ON)
    add_test(NAME tst_panes COMMAND tst_panes)

    # qml/components/window/*.qml alone, each on a PanesController with no listing (offscreen; ERABU_SHOT_DIR=dir saves
    # them in light and dark)
    add_executable(tst_windowui tests/tst_windowui.cpp TabsModel.cpp TabsModel.h PanesController.cpp PanesController.h
                   ListOps.cpp ListOps.h ListStatus.cpp ListStatus.h)
    target_include_directories(tst_windowui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(tst_windowui PRIVATE ERABU_QML_DIR="${PROJECT_SOURCE_DIR}/qml")
    target_link_libraries(tst_windowui PRIVATE Erabu::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test)
    hxui_link(tst_windowui)
    set_target_properties(tst_windowui PROPERTIES AUTOMOC ON)
    add_test(NAME tst_windowui COMMAND tst_windowui)
    set_tests_properties(tst_windowui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HXUI_REDUCED_MOTION=1" TIMEOUT 60)

    # the icon provider under Qt Quick's threaded loading
    add_executable(tst_icons tests/tst_icons.cpp ImageProviders.cpp ImageProviders.h)
    target_include_directories(tst_icons PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(tst_icons PRIVATE Erabu::Core Qt6::Quick Qt6::Test)
    set_target_properties(tst_icons PROPERTIES AUTOMOC ON)
    add_test(NAME tst_icons COMMAND tst_icons)
    set_tests_properties(tst_icons PROPERTIES ENVIRONMENT QT_QPA_PLATFORM=offscreen)

    # ArchiveTasks (extract progress, password and conflict questions) against a scripted engine job
    add_executable(tst_extract tests/tst_extract.cpp ArchiveTasks.cpp ArchiveTasks.h)
    target_include_directories(tst_extract PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(tst_extract PRIVATE Erabu::Core Qt6::Qml Qt6::Test)
    set_target_properties(tst_extract PROPERTIES AUTOMOC ON)
    add_test(NAME tst_extract COMMAND tst_extract)

    # qml/ArchivePrompt.qml's limit card on ArchiveTasks: a job past the bomb ratio / total size asks, 继续 / 取消
    # answer it (ERABU_SHOT_DIR=dir saves the card in light and dark)
    add_executable(tst_extractui tests/tst_extractui.cpp ArchiveTasks.cpp ArchiveTasks.h)
    target_include_directories(tst_extractui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(tst_extractui PRIVATE ERABU_QML_DIR="${PROJECT_SOURCE_DIR}/qml")
    target_link_libraries(tst_extractui PRIVATE Erabu::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test)
    hxui_link(tst_extractui)
    set_target_properties(tst_extractui PROPERTIES AUTOMOC ON)
    add_test(NAME tst_extractui COMMAND tst_extractui)
    set_tests_properties(tst_extractui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HXUI_REDUCED_MOTION=1" TIMEOUT 60)

    # browsing into archives and extracting from the menu, on the real engine (a zip the test writes)
    add_executable(tst_archivebrowse tests/tst_archivebrowse.cpp Picker.cpp PickerFlow.cpp Picker.h Session.h
        Pane.h TabsModel.cpp TabsModel.h PanesController.cpp PanesController.h
        ArchiveBrowser.cpp ArchiveBrowser.h ArchiveMenu.cpp ArchiveMenu.h ArchiveTasks.cpp ArchiveTasks.h EngineTask.cpp EngineTask.h
        FileActions.cpp FileActions.h)
    target_include_directories(tst_archivebrowse PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(tst_archivebrowse PRIVATE Erabu::Core Qt6::Concurrent Qt6::DBus Qt6::Quick Qt6::Test)
    set_target_properties(tst_archivebrowse PROPERTIES AUTOMOC ON)
    add_test(NAME tst_archivebrowse COMMAND tst_archivebrowse)
    set_tests_properties(tst_archivebrowse PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    # compressing from the file manager: Compressor's menu rows and task rows on FileActions, and qml/CompressDialog.qml
    # alone (ERABU_SHOT_DIR=dir saves the dialog in light and dark)
    add_executable(tst_compressui tests/tst_compressui.cpp CompressActions.cpp CompressActions.h FileActions.cpp FileActions.h)
    target_include_directories(tst_compressui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(tst_compressui PRIVATE ERABU_QML_DIR="${PROJECT_SOURCE_DIR}/qml")
    target_link_libraries(tst_compressui PRIVATE Erabu::Core Qt6::DBus Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test)
    hxui_link(tst_compressui)
    set_target_properties(tst_compressui PROPERTIES AUTOMOC ON)
    add_test(NAME tst_compressui COMMAND tst_compressui)
    set_tests_properties(tst_compressui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HX_ERABU_VAULT_FILE=1;HXUI_REDUCED_MOTION=1" TIMEOUT 120)

    # qml/components/menu and qml/components/ops alone, offscreen, on FileActions' controllers
    add_executable(tst_menuopsui tests/tst_menuopsui.cpp FileActions.cpp FileActions.h)
    target_include_directories(tst_menuopsui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(tst_menuopsui PRIVATE ERABU_QML_DIR="${PROJECT_SOURCE_DIR}/qml")
    target_link_libraries(tst_menuopsui PRIVATE Erabu::Core Qt6::DBus Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test)
    hxui_link(tst_menuopsui)
    set_target_properties(tst_menuopsui PROPERTIES AUTOMOC ON)
    add_test(NAME tst_menuopsui COMMAND tst_menuopsui)
    set_tests_properties(tst_menuopsui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HXUI_REDUCED_MOTION=1" TIMEOUT 120)

    # LookMath: Arke's palettes, OKLCH, legible accents and tints (theme.rs), and qml/Look.qml built on it offscreen
    add_executable(tst_look tests/tst_look.cpp LookMath.cpp LookMath.h)
    target_include_directories(tst_look PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(tst_look PRIVATE ERABU_QML_DIR="${PROJECT_SOURCE_DIR}/qml")
    target_link_libraries(tst_look PRIVATE Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test)
    hxui_link(tst_look)
    set_target_properties(tst_look PROPERTIES AUTOMOC ON)
    add_test(NAME tst_look COMMAND tst_look)
    set_tests_properties(tst_look PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    # Prefs, the Settings rows, the commands and their keys, the palette and Home's data, without the window; and the
    # components of qml/components/{home,settings,palette} built offscreen on them (ERABU_SHOT_DIR=dir saves each)
    add_executable(tst_homesettings tests/tst_homesettings.cpp Prefs.cpp Prefs.h SettingsModel.cpp SettingsModel.h
        Commands.cpp Commands.h PaletteModel.cpp PaletteModel.h HomeModel.cpp HomeModel.h LookMath.cpp LookMath.h
        SettingsLinks.cpp SettingsLinks.h)
    target_include_directories(tst_homesettings PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(tst_homesettings PRIVATE ERABU_QML_DIR="${PROJECT_SOURCE_DIR}/qml")
    target_link_libraries(tst_homesettings PRIVATE Erabu::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test)
    hxui_link(tst_homesettings)
    set_target_properties(tst_homesettings PROPERTIES AUTOMOC ON)
    add_test(NAME tst_homesettings COMMAND tst_homesettings)
    set_tests_properties(tst_homesettings PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HXUI_REDUCED_MOTION=1" TIMEOUT 120)

    # qml/KeepSelection.qml on a real DetailList: the selection stays on its files while the rows move
    add_executable(tst_keepselection tests/tst_keepselection.cpp)
    target_compile_definitions(tst_keepselection PRIVATE ERABU_QML_DIR="${PROJECT_SOURCE_DIR}/qml")
    target_link_libraries(tst_keepselection PRIVATE Erabu::Core Qt6::Quick Qt6::Test)
    hxui_link(tst_keepselection)
    set_target_properties(tst_keepselection PROPERTIES AUTOMOC ON)
    add_test(NAME tst_keepselection COMMAND tst_keepselection)
    set_tests_properties(tst_keepselection PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    # ListOps (the marquee's selection, the rows a box reaches, groups), without QML
    add_executable(tst_listops tests/tst_listops.cpp ListOps.cpp ListOps.h)
    target_include_directories(tst_listops PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(tst_listops PRIVATE Erabu::Core Qt6::Qml Qt6::Test)
    set_target_properties(tst_listops PROPERTIES AUTOMOC ON)
    add_test(NAME tst_listops COMMAND tst_listops)

    # the file list's components (qml/components/list) each instantiated offscreen: DetailsView, StatusBar, EmptyFolder
    add_executable(tst_listui tests/tst_listui.cpp ListOps.cpp ListOps.h ListStatus.cpp ListStatus.h)
    target_include_directories(tst_listui PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(tst_listui PRIVATE ERABU_LIST_QML_DIR="${PROJECT_SOURCE_DIR}/qml/components/list")
    target_link_libraries(tst_listui PRIVATE Erabu::Core Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test)
    hxui_link(tst_listui)
    set_target_properties(tst_listui PROPERTIES AUTOMOC ON)
    add_test(NAME tst_listui COMMAND tst_listui)
    set_tests_properties(tst_listui PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HXUI_REDUCED_MOTION=1" TIMEOUT 60)

    # FileActions without QML: menus, the clipboard in Dolphin's formats, jobs, conflicts, undo, open with
    add_executable(tst_fileactions tests/tst_fileactions.cpp FileActions.cpp FileActions.h)
    target_include_directories(tst_fileactions PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_link_libraries(tst_fileactions PRIVATE Erabu::Core Qt6::DBus Qt6::Gui Qt6::Qml Qt6::Test)
    set_target_properties(tst_fileactions PROPERTIES AUTOMOC ON)
    add_test(NAME tst_fileactions COMMAND tst_fileactions)
    set_tests_properties(tst_fileactions PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)

    # the path bar, the search box and the pane row (docs/arke-parity/pathbar-toolbar.md): PathBarModel, SearchController
    # and PaneBarState, and each qml/components/toolbar component alone offscreen (ERABU_SHOT_DIR=dir saves them)
    add_executable(tst_toolbar tests/tst_toolbar.cpp PathBarModel.cpp PathBarModel.h SearchController.cpp SearchController.h
        PaneBarState.cpp PaneBarState.h)
    target_include_directories(tst_toolbar PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(tst_toolbar PRIVATE ERABU_QML_DIR="${PROJECT_SOURCE_DIR}/qml")
    target_link_libraries(tst_toolbar PRIVATE Erabu::Core Qt6::Concurrent Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test)
    hxui_link(tst_toolbar)
    set_target_properties(tst_toolbar PROPERTIES AUTOMOC ON)
    add_test(NAME tst_toolbar COMMAND tst_toolbar)
    set_tests_properties(tst_toolbar PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HXUI_REDUCED_MOTION=1" TIMEOUT 60)

    # the preview pane, Quick Look and the Properties window (qml/components/preview) on their controllers, against
    # real files the test writes (ERABU_SHOT_DIR=dir saves the pane, Quick Look and Properties in light and dark)
    find_package(ZLIB REQUIRED) # the test writes .gz files
    add_executable(tst_preview tests/tst_preview.cpp PreviewController.cpp PreviewController.h PropertiesController.cpp PropertiesController.h)
    target_include_directories(tst_preview PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    target_compile_definitions(tst_preview PRIVATE ERABU_QML_DIR="${PROJECT_SOURCE_DIR}/qml")
    target_link_libraries(tst_preview PRIVATE Erabu::Core Qt6::Concurrent Qt6::Gui Qt6::Qml Qt6::Quick Qt6::Test ZLIB::ZLIB)
    hxui_link(tst_preview)
    set_target_properties(tst_preview PROPERTIES AUTOMOC ON)
    add_test(NAME tst_preview COMMAND tst_preview)
    set_tests_properties(tst_preview PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HXUI_REDUCED_MOTION=1" TIMEOUT 120)

    # the app itself, through QML: the UI loads, every HxErabu singleton QML resolves is main()'s instance and the
    # context menu QML builds for an archive has the archive rows (a QML-built FileActions once had none)
    add_test(NAME tst_selftest COMMAND hx-erabu --self-test)
    set_tests_properties(tst_selftest PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60
        PASS_REGULAR_EXPRESSION "ui ok .* qml ok")
endif()
