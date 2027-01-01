// An archive opened as a folder in the browse window: "/d/game.7z/CG" is the folder CG inside game.7z. Picker hands
// it every navigation; while the path goes through an archive it lists the archive on the engine (streamed, the
// first folder shows as soon as its entries arrive) and feeds FolderModel.showEntries, so the list, grid, sort,
// filter and path bar work as on disk.
//
// Passwords stay out of the way (a password that opened an archive is kept for it until HX-Erabu quits, as Arke
// archive_service.rs keeps it): an archive whose names are readable lists at once with its encrypted files
// marked locked, while a SniffJob tries the remembered passwords in the background. When one works the locks go,
// and `status` says so quietly. Only when every remembered password failed, and the user actually takes a file
// out (open, preview, extract), `prompt` asks; a typed password that works is remembered while the vault is on.
// An archive whose names are encrypted too has to ask before it can list (after the engine's own sniffing).
//
// One browser per pane: each pane's FolderModel gets its own (Picker makes one; a second pane of a split window makes
// another), so two panes can each show an archive, or the same one at two places. ArchiveBrowser::forFolder() finds
// the one showing a folder, which is how the context menu rows (ArchiveMenu.cpp) and FileActions' operations reach the
// pane they were asked in.
//
// A zip that can be changed (zipedit::of, Arke ArchiveTree::changeable) takes deleting, renaming, moving, new folders
// and files put in, each operation one rewrite of the file (ZipEdit.h); `fixedReason` says why another cannot.
//
// The context menu rows are registered into FileActions' table by ArchiveMenu.cpp; they call the actions below.
// Files taken out for preview / open go to archivecache::root() (ArchiveCache.h), pruned by size after each one.
#pragma once

#include "ArchiveIndex.h"
#include "FolderModel.h"
#include "ZipEdit.h"

#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QSharedPointer>
#include <QVariantMap>

#include <functional>
#include <memory>

namespace erabu {

class ArchiveTasks;
class IconTheme;

class ArchiveBrowser : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Picker.archive")
    Q_PROPERTY(bool active READ active NOTIFY activeChanged)
    Q_PROPERTY(QString archive READ archive NOTIFY activeChanged)
    Q_PROPERTY(QString archiveName READ archiveName NOTIFY activeChanged)
    Q_PROPERTY(bool encrypted READ encrypted NOTIFY stateChanged)
    // a zip: its compressed size and ratio show as columns (Arke prefs.rs Col::OF_ZIP)
    Q_PROPERTY(bool zip READ zip NOTIFY stateChanged)
    Q_PROPERTY(bool locked READ locked NOTIFY stateChanged)
    Q_PROPERTY(bool sniffing READ sniffing NOTIFY stateChanged)
    Q_PROPERTY(QString status READ status NOTIFY stateChanged)
    Q_PROPERTY(QString description READ description NOTIFY stateChanged)
    Q_PROPERTY(bool encodingApplies READ encodingApplies NOTIFY stateChanged)
    Q_PROPERTY(QString encoding READ encoding WRITE setEncoding NOTIFY stateChanged)
    Q_PROPERTY(QVariantList encodings READ encodings NOTIFY stateChanged)
    Q_PROPERTY(QString detectedEncoding READ detectedEncoding NOTIFY stateChanged)
    Q_PROPERTY(bool garbled READ garbled NOTIFY stateChanged)
    Q_PROPERTY(QVariantMap prompt READ prompt NOTIFY promptChanged)
    // the open archive can be changed (a zip of one part with nothing in front of it), else why not (Arke archive.fixed_*)
    Q_PROPERTY(bool changeable READ changeable NOTIFY stateChanged)
    Q_PROPERTY(QString fixedReason READ fixedReason NOTIFY stateChanged)
    // a change of the zip is being written
    Q_PROPERTY(bool changing READ changing NOTIFY stateChanged)
    // the archive has nothing to show: empty, or only links / names unsafe to extract (Arke list.empty_archive,
    // list.archive_left_out)
    Q_PROPERTY(QString emptyText READ emptyText NOTIFY stateChanged)

public:
    using Opener = std::function<bool(const QUrl &)>;
    using IsArchive = std::function<bool(const QString &)>;

    ArchiveBrowser(FolderModel *files, QObject *parent = nullptr);
    ~ArchiveBrowser() override;

    void setIconTheme(QSharedPointer<const IconTheme> theme) { m_theme = std::move(theme); }
    void setOpener(Opener open) { m_open = std::move(open); }
    void setTasks(ArchiveTasks *tasks) { m_tasks = tasks; }
    // how a file on disk is recognised as an archive (default: name, else the engine's quick detect)
    void setIsArchive(IsArchive f) { m_isArchive = std::move(f); }
    // whether an archive that is opened goes in rather than to its program (Picker::opensHere, Arke enter.rs:89-93);
    // an archive in this one that does is taken out to the cache and gone into there (packed.rs:88-90), and can't be
    // changed (Unchangeable::Nested)
    void setEntersHere(IsArchive f) { m_entersHere = std::move(f); }
    bool nested(const QString &archive) const;

    // a path that goes through an archive file (or the archive itself)
    bool handles(const QString &path) const;
    // show path (handles() is true): opens the archive if it is not the current one and lists that folder
    void show(const QString &path);
    // navigation left the archive
    void leave();
    // open this file as an archive whatever its name says (Dolphin's 用 HX-Erabu 打开为文件夹 on a disguised one)
    void force(const QString &file);
    bool isFolder(const QString &path) const;
    // open files inside the archive with their default app (extracted to the cache first)
    void open(const QStringList &paths);

    bool active() const { return !m_archive.isEmpty(); }
    QString archive() const { return m_archive; }
    QString archiveName() const;
    bool encrypted() const { return m_index.anyEncrypted() || m_headersEncrypted; }
    bool locked() const { return encrypted() && m_password.isEmpty(); }
    bool zip() const;
    bool changeable() const;
    QString fixedReason() const;
    bool changing() const { return m_changing; }
    QString emptyText() const;

    // the browser whose pane shows `folder` (the open archive contains it, or its FolderModel lists it); nullptr
    static ArchiveBrowser *forFolder(const QString &folder);
    // the browser whose open archive contains `path`; nullptr
    static ArchiveBrowser *holding(const QString &path);
    static QList<ArchiveBrowser *> all();
    QString folder() const; // what the pane shows

    // ---- changing the open zip (Arke remote_shell/archive_ops.rs); paths are "<archive>/<inner>"; each is one
    // rewrite, refused with the reason when the zip cannot be changed. The listing is read again after it
    // deletes items for good (a zip has no trash)
    Q_INVOKABLE void removeItems(const QStringList &paths);
    // renames one item in its folder
    Q_INVOKABLE void renameItem(const QString &path, const QString &newName);
    // a new folder in `folder` (a folder of the open zip), named 新建文件夹 / 新建文件夹 (2) ...; returns the name
    Q_INVOKABLE QString makeFolder(const QString &folder);
    // files and folders from the disk into `folder` of the open zip; move: the originals go to the trash once the new
    // zip is in place. Names already there are refused (Arke Clash::Fail)
    Q_INVOKABLE void putIn(const QStringList &sources, const QString &folder, bool move);
    // a new empty file in `folder`, named 新建文本文件.txt / 新建文本文件 (2).txt ...; returns the name
    Q_INVOKABLE QString makeFile(const QString &folder);
    // items of the open zip into another of its folders (cut and paste inside it)
    Q_INVOKABLE void moveInside(const QStringList &paths, const QString &folder);
    // copies of items of the open zip into another of its folders: out to a staging folder first, then in
    // (archive_ops.rs: what comes from another archive is brought to a staging folder first)
    Q_INVOKABLE void copyInside(const QStringList &paths, const QString &folder);
    // items of the open archive out to a folder on the disk (copy and paste out); move: they are deleted from the zip
    // once they are out
    Q_INVOKABLE void takeOut(const QStringList &paths, const QString &destination, bool move);
    bool sniffing() const { return m_sniffing; }
    QString status() const { return m_status; }
    QString description() const { return m_description; }
    bool encodingApplies() const { return m_index.anyRaw(); }
    QString encoding() const { return QString::fromLatin1(m_encoding); }
    void setEncoding(const QString &encoding);
    QVariantList encodings() const;
    // what "自动识别" picked (Result::encoding of the listing; empty when the format stores Unicode names)
    QString detectedEncoding() const { return QString::fromLatin1(m_detectedEncoding); }
    bool garbled() const { return m_index.anyGarbled(); }
    QVariantMap prompt() const { return m_prompt; }

    // Space: the entry's bytes in the cache, then previewReady(path, local file); text and images only need the start
    Q_INVOKABLE void preview(const QString &path);
    // the files `paths` of this archive as copies on the disk (the cache), asking for the password if it takes one,
    // then `then` with them: what a program is given to open with (Arke packed.rs:51-87 open_packed_with, 91 with_copies)
    void withCopies(const QStringList &paths, std::function<void(const QStringList &)> then);
    Q_INVOKABLE void answerPassword(const QString &password); // empty = give up
    // the conflict card of a change into the zip: skip / overwrite / keepBoth, "" or cancel = change nothing
    Q_INVOKABLE void answerConflict(const QString &choice, bool forAll);
    // 属性 of items inside the open archive, or of the folder shown: what the archive says of them (Arke
    // properties/archived.rs): sizes, 压缩后大小, 比率, CRC-32 of a file, 需要密码; nothing is unpacked
    Q_INVOKABLE QVariantMap properties(const QStringList &paths) const;
    // the start of a text file for the preview, decoded as UTF-8 (else the locale's codec), at most maxBytes
    Q_INVOKABLE static QString readText(const QString &file, int maxBytes = 256 * 1024);
    // the archive menu's actions (ArchiveMenu.cpp)
    Q_INVOKABLE bool contains(const QString &path) const; // path is the open archive or inside it
    bool isForced(const QString &file) const;
    void openAsFolder(const QString &file);   // 打开为文件夹, whatever the file's name says
    // the whole archive next to it ("here") or into "<name>/" ("subdir"); the open one keeps its password and encoding
    void extractWhole(const QStringList &archives, const QString &target);
    // each archive into a new folder of its own in `parent` (the other pane's folder, Arke extract_to_peer)
    void extractEachInto(const QStringList &archives, const QString &parent);
    // the selected entries (paths inside the open archive; folders bring their contents) into destination
    void extractSelected(const QStringList &paths, const QString &destination);
    // Arke's "Extract" (toolbar, background menu): the whole open archive into a new folder beside it
    Q_INVOKABLE void extractAll() { extractWhole({m_archive}, QStringLiteral("subdir")); }
    // 解压到…: the window asks for a folder (chooseDestination), then extractInto()
    void askDestination(const QString &archive, const QStringList &paths = {});

signals:
    void activeChanged();
    void stateChanged();
    void promptChanged();
    void previewReady(const QString &path, const QString &localFile);
    void notice(const QString &text); // something went wrong taking a file out (unlocking is only `status`)
    void told(const QString &text);   // worth knowing, nothing wrong (the first file opened is a copy)
    void zipChanged(const QString &folder, const QStringList &select); // a change is in: the listing shows it
    void chooseDestination(const QString &archive, int selected); // 解压到...: ask for a folder, then extractInto()
    void navigateRequested(const QString &path);    // 打开为文件夹 from the menu

public:
    // the folder chosen after chooseDestination: the whole archive, or the entries askDestination was given
    Q_INVOKABLE void extractInto(const QString &archive, const QString &folder);

private:
    struct Private;
    enum class Purpose { Open, Preview, Copies };
    std::function<void(const QStringList &)> m_copiesThen; // Purpose::Copies: who waits for the copies
    void openArchive(const QString &archive);
    void startListing();
    void startSniffing();
    void refresh();
    void fetch(const QStringList &inner, Purpose purpose);
    void runFetch(const QStringList &inner, Purpose purpose);
    void ask(const QString &kind, int attempt);
    void unlocked(const QString &password, const QString &reason, bool typed);
    QString cacheDir() const;

    FolderModel *m_files;
    QSharedPointer<const IconTheme> m_theme;
    Opener m_open;
    ArchiveTasks *m_tasks = nullptr; // main()'s, outlives the window
    IsArchive m_isArchive;
    IsArchive m_entersHere;

    QString m_archive;    // the archive file, empty when not inside one
    QString m_inner;      // the folder shown inside it
    ArchiveIndex m_index;
    QByteArray m_encoding;
    QByteArray m_detectedEncoding;
    QStringList m_destinationFor; // the entries 解压到… was asked for (empty: the whole archive)
    QString m_password;   // the one that works, once known (sniffed or typed)
    QString m_comment;
    bool m_headersEncrypted = false;
    bool m_listing = false;
    bool m_sniffing = false;
    bool m_sniffFailed = false;
    QString m_status;
    QString m_description;
    QString m_error;
    QVariantMap m_prompt;
    // what waits for the password: a fetch (open / preview) or the listing itself
    QStringList m_pendingFetch;
    Purpose m_pendingPurpose = Purpose::Open;
    bool m_fetchAfterSniff = false;
    bool m_changing = false;
    void changeZip(const QList<zipedit::Change> &changes, const QString &selectInFolder, const QStringList &select,
                   const QStringList &trashAfter, const QStringList &removeAfter = {});
    bool taken(const QString &inner) const;
    void settleClashes(const QList<zipedit::Change> &changes, std::function<void(const QList<zipedit::Change> &)> then);
    void askClash();
    void applyClash(int i, const QString &choice);
    static QStringList namesOf(const QList<zipedit::Change> &changes);
    QList<zipedit::Change> addChanges(const QStringList &sources, const QString &folder, QStringList *names);
    QString inner(const QString &path) const; // "<archive>/x/y" -> "x/y"; "" for the archive itself
    std::unique_ptr<Private> d;
};

} // namespace erabu
