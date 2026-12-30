# erabu-viewbench: the list and grid views offscreen on one folder (open, scroll and sort frame times);
# off by default, -DERABU_BUILD_BENCH=ON. The model-only numbers come from `hx-erabu bench --list DIR`
qt_add_executable(erabu-viewbench viewbench.cpp ${PROJECT_SOURCE_DIR}/src/app/ImageProviders.cpp)
target_include_directories(erabu-viewbench PRIVATE ${PROJECT_SOURCE_DIR}/src/app)
target_link_libraries(erabu-viewbench PRIVATE Erabu::Core Qt6::Quick Qt6::QuickControls2)
set_target_properties(erabu-viewbench PROPERTIES AUTOMOC ON)
hxui_link(erabu-viewbench)
