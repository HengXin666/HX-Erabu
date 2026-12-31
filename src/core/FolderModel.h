// The files of one folder for the list and the grid: listed off the GUI thread, kept live by inotify,
// filtered (type filter, hidden files, noise rules, typed text) and naturally sorted. An archive's inside is shown
// through the same model from entries the archive browser hands it (showEntries)
#pragma once

#include "FileFilter.h"
#include "HideRules.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QFileSystemWatcher>
#include <QSet>
#include <QSharedPointer>
#include <QTimer>

namespace erabu {

class IconTheme;

// the folder value that lists recently used files instead of a directory
inline constexpr char kRecentFolder[] = "recent:///";

struct Entry
{
    QString name;
    QString path;
    QString mime;
    QString icon; // url: a VS Code theme svg or image://erabu-icon/<freedesktop name>
    qint64 size = 0;
    QDateTime modified;
    bool isDir = false;
    bool hidden = false;
    bool noise = false;
    bool thumbable = false;
    qint64 packedSize = -1; // inside an archive: compressed size, -1 unknown
    bool locked = false;    // inside an archive: encrypted and no password known yet
};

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
    // a listing someone else makes (the inside of an archive): shown under the same filters and sort, no
    // watcher, no disk listing. Called again with the same folder as more entries stream in
    void showEntries(const QString &folder, const QList<Entry> &entries, bool loading, const QString &error = {});
    bool showHidden() const { return m_showHidden; }
    void setShowHidden(bool on);
    bool showNoise() const { return m_showNoise; }
    void setShowNoise(bool on);
    bool directoriesOnly() const { return m_dirsOnly; }
    void setDirectoriesOnly(bool on);
    QString filterText() const { return m_text; }
    void setFilterText(const QString &text);
    QString sortKey() const { return m_sortKey; }
    bool ascending() const { return m_ascending; }
    int hiddenCount() const { return m_hiddenCount; }
    bool loading() const { return m_loading; }
    QString error() const { return m_error; }

    void setTypeFilter(const FileFilter &filter);
    void setIconTheme(QSharedPointer<const IconTheme> theme) { m_theme = std::move(theme); }
    Q_INVOKABLE void sortBy(const QString &key, bool ascending);
    Q_INVOKABLE QVariantMap get(int row) const;
    Q_INVOKABLE int indexOfName(const QString &name) const;
    Q_INVOKABLE void reload();
    const Entry *entry(int row) const;

    // image types the GUI can decode for thumbnails (QImageReader::supportedMimeTypes); set once at startup
    static void setDecodableMimes(const QStringList &mimes);
    // lists a folder synchronously (the worker body; public for tests)
    static QList<Entry> list(const QString &folder, const IconTheme *theme, const HideRules &rules, QString *error);
    // mime and icon of a file or folder by its name (what list() does per entry, without touching the disk)
    static void describe(Entry &e, const IconTheme *theme);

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

private:
    static QSet<QString> &decodableMimes();
    void startListing();
    void finishListing(quint64 generation, const QList<Entry> &entries, const QString &error);
    void apply(bool forceReset);
    bool accepts(const Entry &e) const;
    QList<Entry> sorted(QList<Entry> rows) const;

    QString m_folder;
    bool m_showHidden = false;
    bool m_showNoise = false;
    bool m_dirsOnly = false;
    QString m_text;
    QString m_sortKey = QStringLiteral("name");
    bool m_ascending = true;
    FilterMatcher m_type;
    HideRules m_rules;
    QSharedPointer<const IconTheme> m_theme;
    QList<Entry> m_all;
    QList<Entry> m_rows;
    int m_hiddenCount = 0;
    bool m_loading = false;
    QString m_error;
    quint64 m_generation = 0;
    bool m_external = false;
    QFileSystemWatcher m_watcher;
    QTimer m_relist;
};

} // namespace erabu
