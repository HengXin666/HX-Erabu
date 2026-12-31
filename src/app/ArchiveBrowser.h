// An archive opened as a folder in the browse window: "/d/game.7z/CG" is the folder CG inside game.7z. Picker hands
// it every navigation; while the path goes through an archive it lists the archive on the engine (streamed, the
// first folder shows as soon as its entries arrive) and feeds FolderModel.showEntries, so the list, grid, sort,
// filter and path bar work as on disk.
//
// Passwords stay out of the way: an archive whose names are readable lists at once with its encrypted files
// marked locked, while a SniffJob tries the remembered passwords in the background. When one works the locks go,
// and `status` says so quietly. Only when every remembered password failed, and the user actually takes a file
// out (open, preview, extract), `prompt` asks; a typed password that works is remembered while the vault is on.
// An archive whose names are encrypted too has to ask before it can list (after the engine's own sniffing).
//
// Context menu entry point (feat/context-menu): menuItems(paths) gives Menu model entries for archives on disk
// and for files inside one; trigger(id, paths) runs them.
#pragma once

#include "ArchiveIndex.h"
#include "FolderModel.h"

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
    Q_PROPERTY(bool locked READ locked NOTIFY stateChanged)
    Q_PROPERTY(bool sniffing READ sniffing NOTIFY stateChanged)
    Q_PROPERTY(QString status READ status NOTIFY stateChanged)
    Q_PROPERTY(QString description READ description NOTIFY stateChanged)
    Q_PROPERTY(bool encodingApplies READ encodingApplies NOTIFY stateChanged)
    Q_PROPERTY(QString encoding READ encoding WRITE setEncoding NOTIFY stateChanged)
    Q_PROPERTY(QVariantList encodings READ encodings CONSTANT)
    Q_PROPERTY(QVariantMap prompt READ prompt NOTIFY promptChanged)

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
    bool sniffing() const { return m_sniffing; }
    QString status() const { return m_status; }
    QString description() const { return m_description; }
    bool encodingApplies() const { return m_index.anyRaw(); }
    QString encoding() const { return QString::fromLatin1(m_encoding); }
    void setEncoding(const QString &encoding);
    QVariantList encodings() const;
    QVariantMap prompt() const { return m_prompt; }

    // Space: the entry's bytes in the cache, then previewReady(path, local file); text and images only need the start
    Q_INVOKABLE void preview(const QString &path);
    Q_INVOKABLE void answerPassword(const QString &password); // empty = give up
    // the start of a text file for the preview, decoded as UTF-8 (else the locale's codec), at most maxBytes
    Q_INVOKABLE static QString readText(const QString &file, int maxBytes = 256 * 1024);
    // the archive menu: entries for Menu's model, then trigger(id, paths)
    Q_INVOKABLE QVariantList menuItems(const QStringList &paths) const;
    Q_INVOKABLE void trigger(const QString &id, const QStringList &paths);

signals:
    void activeChanged();
    void stateChanged();
    void promptChanged();
    void previewReady(const QString &path, const QString &localFile);
    void notice(const QString &text); // something went wrong taking a file out (unlocking is only `status`)
    void chooseDestination(const QString &archive); // 解压到...: the window asks for a folder, then extractInto()
    void navigateRequested(const QString &path);    // 打开为文件夹 from the menu

public:
    Q_INVOKABLE void extractInto(const QString &archive, const QString &folder);

private:
    struct Private;
    enum class Purpose { Open, Preview };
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

    QString m_archive;    // the archive file, empty when not inside one
    QString m_inner;      // the folder shown inside it
    ArchiveIndex m_index;
    QByteArray m_encoding;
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
    std::unique_ptr<Private> d;
};

} // namespace erabu
