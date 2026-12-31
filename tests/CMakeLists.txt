# Qt Test suite for erabucore; each tst_*.cpp is one executable and one ctest entry
set(ERABU_TESTS tst_request tst_desktopfiles tst_icontheme tst_foldermodel tst_integration tst_archiveindex)
foreach(name IN LISTS ERABU_TESTS)
    add_executable(${name} ${name}.cpp)
    target_link_libraries(${name} PRIVATE erabucore Qt6::Test)
    set_target_properties(${name} PROPERTIES AUTOMOC ON)
    add_test(NAME ${name} COMMAND ${name})
    set_tests_properties(${name} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 60)
endforeach()
