# erabucore: request parsing, filters, KDE file readers, folder listing, file jobs, trash, menus, open-with, desktop integration files, the archive engine and writer; Qt Core (+ libarchive; HX-UI-Qt UpdateCore for the versioned state files), unit tested
add_library(erabucore STATIC
    ArchiveCache.cpp ArchiveCache.h
    ArchiveIndex.cpp ArchiveIndex.h
    BatchRename.cpp BatchRename.h
    ConflictResolver.cpp ConflictResolver.h Conflicts.h
    CommandList.cpp CommandList.h CommandListData.cpp
    CustomCommands.cpp CustomCommands.h
    DesktopFiles.cpp DesktopFiles.h
    DropPolicy.cpp DropPolicy.h
    Favorites.cpp Favorites.h
    FileClipboard.cpp FileClipboard.h
    FileJob.cpp FileJob.h
    FileOpsQueue.cpp FileOpsQueue.h
    FileFilter.cpp FileFilter.h
    FolderListing.cpp FolderListing.h
    FolderModel.cpp FolderModel.h
    FolderSizes.cpp FolderSizes.h
    ListColumns.cpp ListColumns.h
    ListText.cpp ListText.h
    TagColors.cpp TagColors.h
    FolderWorker.cpp FolderWorker.h
    FuzzyRank.cpp FuzzyRank.h
    HideRules.cpp HideRules.h
    IconTheme.cpp IconTheme.h
    Integration.cpp Integration.h integration.qrc ArchiveDefaults.cpp ArchiveDefaults.h
    MenuAccess.cpp MenuAccess.h
    MenuEntries.cpp MenuEntries.h
    MenuLayout.cpp MenuLayout.h
    MenuRegistry.cpp MenuRegistry.h
    MimeApps.cpp MimeApps.h
    Mounts.cpp Mounts.h
    NaturalSort.cpp NaturalSort.h
    OfficePreview.cpp OfficePreview.h
    PathInput.cpp PathInput.h
    PathText.cpp PathText.h
    Pinyin.cpp Pinyin.h pinyin.qrc
    NetPlaces.cpp NetPlaces.h
    PickRequest.cpp PickRequest.h
    PreviewData.cpp PreviewData.h
    SearchQuery.cpp SearchQuery.h
    ServiceMenus.cpp ServiceMenus.h
    SettingsRegistry.cpp SettingsRegistry.h SettingsRegistryData.cpp
    SettingsStore.cpp SettingsStore.h
    StandardMenu.cpp StandardMenu.h
    SubfolderSearch.cpp SubfolderSearch.h
    ThumbnailCache.cpp ThumbnailCache.h
    Trash.cpp Trash.h
    TrashBin.cpp TrashBin.h
    UndoStack.cpp UndoStack.h
    UDisksModel.cpp UDisksModel.h
    UserPlaces.cpp UserPlaces.h
    ViewStore.cpp ViewStore.h
    ZipEdit.cpp ZipEdit.h
    ArchiveNames.cpp ArchiveNames.h
    PeerFolder.cpp PeerFolder.h
    archive/ArchiveEngine.h archive/ArchiveWriter.h archive/Internal.h
    archive/Codec.cpp archive/Detect.cpp archive/Engine.cpp archive/Jobs.cpp archive/Libarchive.cpp archive/Marker.cpp
    archive/Crypto.cpp archive/Probe.cpp archive/SevenZip.cpp archive/SevenZipCheck.cpp archive/Sniff.cpp archive/Vault.cpp archive/ArchiveWriter.cpp
)
add_library(Erabu::Core ALIAS erabucore)
target_include_directories(erabucore PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/archive)
# libarchive (system package: libarchive-dev / libarchive) reads zip, tar.*, iso, cpio and plain 7z/rar in process
find_package(LibArchive 3.6 REQUIRED)
# liblzma (liblzma-dev / xz): the in-process 7z password check decodes LZMA/LZMA2 and their BCJ/delta filters
find_package(LibLZMA REQUIRED)
find_package(Threads REQUIRED)
find_package(ZLIB REQUIRED) # zip pseudo-encryption check inflates a few KiB
target_link_libraries(erabucore PUBLIC Qt6::Core HxUi::UpdateCore PRIVATE LibArchive::LibArchive LibLZMA::LibLZMA Threads::Threads ZLIB::ZLIB)
set_target_properties(erabucore PROPERTIES AUTOMOC ON AUTORCC ON POSITION_INDEPENDENT_CODE ON)
target_compile_options(erabucore PRIVATE $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic>)
