# erabucore: request parsing, filters, KDE file readers, folder listing, desktop integration files; Qt Core only, unit tested
add_library(erabucore STATIC
    ArchiveIndex.cpp ArchiveIndex.h
    DesktopFiles.cpp DesktopFiles.h
    FileFilter.cpp FileFilter.h
    FolderListing.cpp FolderListing.h
    FolderModel.cpp FolderModel.h
    FolderWorker.cpp FolderWorker.h
    HideRules.cpp HideRules.h
    IconTheme.cpp IconTheme.h
    Integration.cpp Integration.h integration.qrc
    Mounts.cpp Mounts.h
    NaturalSort.cpp NaturalSort.h
    PickRequest.cpp PickRequest.h
    ThumbnailCache.cpp ThumbnailCache.h
    ViewStore.cpp ViewStore.h
)
add_library(Erabu::Core ALIAS erabucore)
target_include_directories(erabucore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(erabucore PUBLIC Qt6::Core)
set_target_properties(erabucore PROPERTIES AUTOMOC ON AUTORCC ON POSITION_INDEPENDENT_CODE ON)
target_compile_options(erabucore PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic>)
