# Qt Test suite for erabucore; each tst_*.cpp is one executable and one ctest entry
set(ERABU_TESTS tst_request tst_desktopfiles tst_icontheme tst_foldermodel tst_menu tst_filejob tst_mimeapps tst_integration
    tst_archiveindex tst_batchrename tst_customcommands tst_statefiles tst_listtext tst_listcolumns tst_foldersizes
    tst_pathtext tst_pathinput tst_searchquery tst_zipedit tst_menuops tst_places tst_settings)
foreach(name IN LISTS ERABU_TESTS)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE erabucore Qt6::Test)
    set_target_properties(${name} PROPERTIES AUTOMOC ON)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
endforeach()

# the archive engine: fixtures are generated at test time with 7zz/zip/ffmpeg when present (QSKIP otherwise); the
# RAR samples in fixtures/rar come from rarfile's test suite (ISC, see fixtures/rar/README)
add_executable(erabu-extract extract_main.cpp ${PROJECT_SOURCE_DIR}/src/app/ExtractCli.cpp)
target_include_directories(erabu-extract PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(erabu-extract PRIVATE erabucore)
# erabu-detectbench: one detect() timed (Quick / Deep / the folder marker's budget), for the PR's 1 GB / 4 GB numbers
add_executable(erabu-detectbench detect_bench.cpp)
target_link_libraries(erabu-detectbench PRIVATE erabucore)
add_executable(tst_archive tst_archive.cpp)
target_link_libraries(tst_archive PRIVATE erabucore Qt6::Test)
set_target_properties(tst_archive PROPERTIES AUTOMOC ON)
target_compile_definitions(tst_archive PRIVATE ERABU_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    ERABU_EXTRACT_CLI="$<TARGET_FILE:erabu-extract>")
add_dependencies(tst_archive erabu-extract)
add_test(NAME tst_archive COMMAND tst_archive)
set_tests_properties(tst_archive PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HX_ERABU_VAULT_FILE=1" TIMEOUT 300)

# QAbstractItemModelTester checks the GUI roles through QMetaType(QMetaType::QPixmap); without Qt Gui loaded that
# warns "invalid type, type id: 4097" (Qt 6.8 to 6.12.1). With Gui the check runs instead of the warning
target_link_libraries(tst_foldermodel PRIVATE Qt6::Gui)
# the same crypto and 7z checks on the portable SHA-256 / AES code paths (no SHA-NI / AES-NI)
add_test(NAME tst_archive_portable COMMAND tst_archive cryptoKnownAnswers sevenZipInProcess)
set_tests_properties(tst_archive_portable PROPERTIES
    ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HX_ERABU_VAULT_FILE=1;HX_ERABU_NO_SHANI=1;HX_ERABU_NO_AESNI=1" TIMEOUT 300)

# bench_sniff: sniff() wall time and CPU (incl. 7zz children) over 100 candidates per format; not a ctest
add_executable(bench_sniff bench_sniff.cpp)
target_link_libraries(bench_sniff PRIVATE erabucore)
target_compile_definitions(bench_sniff PRIVATE ERABU_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")

# ArchiveWriter: round trips through the engine (7z / AES zip need 7zz), a sparse file past 4 GiB (zip64; set
# ERABU_SKIP_LARGE to leave it out), cancel / pause, conflicts, and `hx-erabu compress` through erabu-compress
add_executable(erabu-compress compress_main.cpp ${PROJECT_SOURCE_DIR}/src/app/CompressCli.cpp)
target_include_directories(erabu-compress PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(erabu-compress PRIVATE erabucore)
add_executable(tst_archivewrite tst_archivewrite.cpp)
target_link_libraries(tst_archivewrite PRIVATE erabucore Qt6::Test)
set_target_properties(tst_archivewrite PROPERTIES AUTOMOC ON)
target_compile_definitions(tst_archivewrite PRIVATE ERABU_COMPRESS_CLI="$<TARGET_FILE:erabu-compress>")
add_dependencies(tst_archivewrite erabu-compress)
add_test(NAME tst_archivewrite COMMAND tst_archivewrite)
set_tests_properties(tst_archivewrite PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HX_ERABU_VAULT_FILE=1" TIMEOUT 900)

# hostile archives (zip-slip variants, links, devices, bombs, damaged files, a dying 7zz) and the fuzz regression
# corpus (tests/fuzz/regress) replayed through detect/list/extract
find_package(LibArchive 3.6 REQUIRED)
add_executable(tst_archive_hostile tst_archive_hostile.cpp)
target_link_libraries(tst_archive_hostile PRIVATE erabucore Qt6::Test LibArchive::LibArchive)
set_target_properties(tst_archive_hostile PROPERTIES AUTOMOC ON)
target_compile_definitions(tst_archive_hostile PRIVATE ERABU_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
    ERABU_FUZZ_REGRESS="${CMAKE_CURRENT_SOURCE_DIR}/fuzz/regress" ERABU_EXTRACT_CLI="$<TARGET_FILE:erabu-extract>")
add_dependencies(tst_archive_hostile erabu-extract)
add_test(NAME tst_archive_hostile COMMAND tst_archive_hostile)
set_tests_properties(tst_archive_hostile PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;HX_ERABU_VAULT_FILE=1" TIMEOUT 300)
add_subdirectory(fuzz)

# packaging/setup.sh update / rollback through HX-UI-Qt's hx-appimage-install.sh, against fake releases and AppImages
add_executable(fake_appimage setup/fake_appimage.cpp)
target_compile_definitions(fake_appimage PRIVATE FAKE_INSTALLER="${HXUI_APPIMAGE_INSTALL_SCRIPT}")
add_test(NAME setup_update
         COMMAND bash ${CMAKE_CURRENT_SOURCE_DIR}/setup/test_setup_update.sh ${PROJECT_SOURCE_DIR}/packaging/setup.sh
                 $<TARGET_FILE:fake_appimage>)
set_tests_properties(setup_update PROPERTIES TIMEOUT 120)
