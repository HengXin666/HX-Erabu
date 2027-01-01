// The Properties window's state for QML (PropertiesDialog.qml): Arke's crates/app/src/properties.rs and
// properties/{facts,cards,count,hash,read,rename,view}.rs without the drawing. One scrolling page of cards: what the
// item is (icon or picture, the name to rename in place, a line or two under it), quick actions, General, Time,
// Attributes and security (read-only, hidden, apply inside, SHA-256), and for folders Where the space goes. Folders
// are walked on a worker as soon as the paths are set (count.rs); Stop ends the walk; the window going ends it too.
#pragma once

#include "PreviewData.h"

#include <QObject>
#include <QUrl>
#include <QVariant>
#include <QtQmlIntegration>

#include <atomic>
#include <memory>

class PropertiesController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(QStringList paths READ paths WRITE setPaths NOTIFY pathsChanged)
    Q_PROPERTY(bool single READ single NOTIFY pathsChanged)
    Q_PROPERTY(bool anyFolder READ anyFolder NOTIFY pathsChanged)
    Q_PROPERTY(bool isFile READ isFile NOTIFY pathsChanged)
    Q_PROPERTY(bool isDrive READ isDrive NOTIFY pathsChanged)
    Q_PROPERTY(QString title READ title NOTIFY changed)          // window.rs:194 window_title
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString iconName READ iconName NOTIFY changed)
    Q_PROPERTY(QUrl picture READ picture NOTIFY changed)         // read.rs:134 hero_of: a photo's own picture
    Q_PROPERTY(QStringList summaryLines READ summaryLines NOTIFY changed) // facts.rs:77
    Q_PROPERTY(QVariantList generalRows READ generalRows NOTIFY changed)  // facts.rs:145 info_rows (not time)
    Q_PROPERTY(QVariantList timeRows READ timeRows NOTIFY changed)
    Q_PROPERTY(QString opensWith READ opensWith NOTIFY changed)   // cards.rs:422
    Q_PROPERTY(QString linkTarget READ linkTarget NOTIFY changed) // cards.rs:334-341
    Q_PROPERTY(QString readOnly READ readOnly NOTIFY changed)     // on off mixed
    Q_PROPERTY(QString hidden READ hidden NOTIFY changed)
    Q_PROPERTY(bool recursive READ recursive WRITE setRecursive NOTIFY changed)
    Q_PROPERTY(QString counting READ counting NOTIFY changed)     // running done stopped
    Q_PROPERTY(QVariantMap space READ space NOTIFY changed)       // facts.rs:245 space_view
    Q_PROPERTY(QString hashState READ hashState NOTIFY changed)   // idle running done failed
    Q_PROPERTY(int hashPercent READ hashPercent NOTIFY changed)
    Q_PROPERTY(QString hash READ hash NOTIFY changed)
    Q_PROPERTY(QString nameError READ nameError NOTIFY changed)
    Q_PROPERTY(QString attrError READ attrError NOTIFY changed)

public:
    explicit PropertiesController(QObject *parent = nullptr);
    ~PropertiesController() override;

    QStringList paths() const { return m_paths; }
    void setPaths(const QStringList &paths);
    bool single() const { return m_facts.size() == 1; }
    bool anyFolder() const;
    bool isFile() const { return single() && !m_facts.first().isDir; }
    bool isDrive() const { return m_drive; }
    QString title() const;
    QString name() const;
    QString iconName() const;
    QUrl picture() const;
    QStringList summaryLines() const;
    QVariantList generalRows() const;
    QVariantList timeRows() const;
    QString opensWith() const { return m_app; }
    QString linkTarget() const;
    QString readOnly() const;
    QString hidden() const;
    bool recursive() const { return m_recursive; }
    void setRecursive(bool on);
    QString counting() const { return m_counting; }
    QVariantMap space() const;
    QString hashState() const { return m_hashState; }
    int hashPercent() const { return m_hashPercent; }
    QString hash() const { return m_hash; }
    QString nameError() const { return m_nameError; }
    QString attrError() const { return m_attrError; }

    // rename.rs: the name box, applied on Enter / leaving it; "" on success (and `paths` follows the new name)
    Q_INVOKABLE QString rename(const QString &newName);
    Q_INVOKABLE void setReadOnlyOn(bool on);
    Q_INVOKABLE void stopCounting();
    Q_INVOKABLE void startHash();
    Q_INVOKABLE void cancelHash();
    // the window closes: walks and the checksum stop with it (properties.rs:246-252)
    Q_INVOKABLE void release();

Q_SIGNALS:
    void pathsChanged();
    void changed();
    void counted(); // the walk ended (tests)
    void hashed();  // the checksum ended (tests)

private:
    void refreshFacts();
    void startWalk();

    QStringList m_paths;
    QList<erabu::preview::Facts> m_facts;
    std::optional<erabu::preview::PhotoInfo> m_photo;
    QSize m_photoSize;
    bool m_drive = false;
    QString m_driveFs;
    qint64 m_driveFree = -1, m_driveTotal = -1;
    QString m_app;
    bool m_recursive = false;
    QString m_counting = QStringLiteral("done");
    erabu::preview::Usage m_usage;
    bool m_haveUsage = false;
    std::shared_ptr<std::atomic_bool> m_cancel;
    std::shared_ptr<std::atomic_bool> m_hashCancel;
    QString m_hashState = QStringLiteral("idle");
    int m_hashPercent = 0;
    QString m_hash;
    QString m_nameError, m_attrError;
    quint64 m_generation = 0;
};
