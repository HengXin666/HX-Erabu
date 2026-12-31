// The files of one folder for the list and the grid. The GUI-thread face of FolderWorker: it forwards the folder and
// the view parameters to the worker thread and replays the worker's steps (FolderListing.h) as model signals.
// Listing, statting, filtering (type filter, hidden files, noise rules, typed text), natural sorting and inotify
// diffs all run on the worker; the GUI thread holds one immutable View and does O(changed rows) per update.
// Setters return at once; the rows follow when the worker answers (settled() says the newest request is in).
// An archive's inside comes through the same model: showEntries hands the worker entries someone else listed
#pragma once

#include "FileFilter.h"
#include "FolderListing.h"

#include <QAbstractListModel>
#include <QHash>
#include <QSet>
#include <QSharedPointer>
#include <QThread>

namespace erabu {

class FolderWorker;
class HideRules;
class IconTheme;

class FolderModel : public QAbstractListModel
{
    Q_OBJECT
    Q_PROPERTY(QString folder READ folder WRITE setFolder NOTIFY folderChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY showHiddenChanged)
    Q_PROPERTY(bool showNoise READ showNoise WRITE setShowNoise NOTIFY showNoiseChanged)
    Q_PROPERTY(bool directoriesOnly READ directoriesOnly WRITE setDirectoriesOnly NOTIFY directoriesOnlyChanged)
    Q_PROPERTY(QString filterText READ filterText WRITE setFilterText NOTIFY filterTextChanged)
    Q_PROPERTY(QString sortKey READ sortKey NOTIFY sortChanged)
    Q_PROPERTY(bool ascending READ ascending NOTIFY sortChanged)
    Q_PROPERTY(int count READ rowCount NOTIFY countChanged)
    Q_PROPERTY(int hiddenCount READ hiddenCount NOTIFY countChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged)
    Q_PROPERTY(QString error READ error NOTIFY loadingChanged)

public:
    enum Role { NameRole = Qt::UserRole + 1, PathRole, UrlRole, IsDirRole, SizeRole, SizeTextRole, ModifiedRole,
                ModifiedTextRole, MimeRole, IconRole, ThumbRole, DimRole, SourceRole, TitleRole, SubtitleRole, CompactRole,
                PackedTextRole, RatioTextRole, LockedRole };
    Q_ENUM(Role)

    explicit FolderModel(QObject *parent = nullptr);
    ~FolderModel() override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;

    QString folder() const { return m_folder; }
    void setFolder(const QString &folder);
    // a listing someone else makes (the inside of an archive): the worker filters and sorts it as a folder read
    // from disk, with no disk reads and no watch. Called again with the same folder as more entries stream in or
    // a lock comes off; folder must not exist on disk (it goes through the archive file)
    void showEntries(const QString &folder, std::vector<Entry> entries, bool loading, const QString &error = {});
    bool showHidden() const { return m_params.showHidden; }
    void setShowHidden(bool on);
    bool showNoise() const { return m_params.showNoise; }
    void setShowNoise(bool on);
    bool directoriesOnly() const { return m_params.dirsOnly; }
    void setDirectoriesOnly(bool on);
    QString filterText() const { return m_params.text; }
    void setFilterText(const QString &text);
    QString sortKey() const { return m_params.sortKey; }
    bool ascending() const { return m_params.ascending; }
    int hiddenCount() const { return m_view ? m_view->hidden : 0; }
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }
    // true when the rows answer the newest folder, filter and sort request and the folder is fully read
    bool isSettled() const { return m_settled; }

    void setTypeFilter(const FileFilter &filter);
    void setIconTheme(QSharedPointer<const IconTheme> theme) { m_theme = std::move(theme); m_lazy.clear(); }
    Q_INVOKABLE void sortBy(const QString &key, bool ascending);
    Q_INVOKABLE QVariantMap get(int row) const;
    Q_INVOKABLE int indexOfName(const QString &name) const;
    // the names of rows, and the rows of names (-1 dropped, in row order): views keep their selection by name
    // across aboutToReorder() / reordered(), since a sort switch or a file added on disk moves rows
    Q_INVOKABLE QStringList namesOf(const QVariantList &rows) const;
    Q_INVOKABLE QVariantList rowsOfNames(const QStringList &names) const;
    Q_INVOKABLE void reload();
    const Entry *entry(int row) const;
    QString pathOf(int row) const;

    // image types the GUI can decode for thumbnails (QImageReader::supportedMimeTypes); set once at startup
    static void setDecodableMimes(const QStringList &mimes);
    // lists a folder synchronously, in directory order, stat'ed (tests and the bench)
    static QList<Entry> list(const QString &folder, const IconTheme *theme, const HideRules &rules, QString *error);

signals:
    void folderChanged();
    void showHiddenChanged();
    void showNoiseChanged();
    void directoriesOnlyChanged();
    void filterTextChanged();
    void sortChanged();
    void countChanged();
    void loadingChanged();
    void listed();
    void settled();
    // around an update that inserts, removes or moves rows (not a reset: that is a new folder)
    void aboutToReorder();
    void reordered();

private:
    // what a visible row needs and a sort does not: worked out on first use, kept per path
    struct Lazy
    {
        QString mime;
        QString icon;
        bool thumbable = false;
    };

    static QSet<QString> &decodableMimes();
    void pushParams();
    void applyUpdate(Update u);
    void release(std::vector<ViewPtr> views);
    const Lazy &lazy(int row) const;

    QThread m_thread;
    FolderWorker *m_worker = nullptr;
    QString m_folder;
    ViewParams m_params;
    quint64 m_session = 0;
    quint64 m_paramsSeq = 0;
    ViewPtr m_view;
    bool m_loading = false;
    bool m_settled = true;
    QString m_error;
    QSharedPointer<const IconTheme> m_theme;
    mutable QHash<QString, Lazy> m_lazy;
    bool m_external = false; // the rows came from showEntries
};

} // namespace erabu
