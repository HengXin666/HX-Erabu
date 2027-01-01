// The preview of one item for QML (PreviewPane.qml, QuickLookWindow.qml): Arke's PreviewPane state
// (crates/app/src/explorer/preview/pane.rs, load.rs, folder_total.rs, preview.rs), without any drawing. The view
// sets `path` (the item under the cursor or the only selected one; preview.rs:446-477 preview_target decides which) and
// `selection`; the controller waits PREVIEW_DELAY after the last change, reads on a worker (erabu::preview::load),
// drops a read that lands for an item left behind, and says what to draw through the properties below. Several
// selected items: `summary` (preview.rs:1170-1262). Nothing runs while `active` is false (the pane hidden and Quick
// Look closed), so idle stays at 0 CPU.
#pragma once

#include "PreviewData.h"

#include <QObject>
#include <QSize>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <QtQmlIntegration>

#include <atomic>
#include <memory>

class PreviewController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // what the view hands over
    Q_PROPERTY(QString path READ path WRITE setPath NOTIFY pathChanged)
    Q_PROPERTY(QStringList selection READ selection WRITE setSelection NOTIFY selectionChanged)
    Q_PROPERTY(QVariantMap fallback READ fallback WRITE setFallback NOTIFY changed) // name / mime / size of an item not on disk
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY activeChanged)
    Q_PROPERTY(bool showHidden READ showHidden WRITE setShowHidden NOTIFY changed)
    Q_PROPERTY(bool totalsOnRequest READ totalsOnRequest WRITE setTotalsOnRequest NOTIFY changed)
    Q_PROPERTY(QSize pageTarget READ pageTarget WRITE setPageTarget NOTIFY changed) // device pixels a PDF page fits
    Q_PROPERTY(int delay READ delay WRITE setDelay NOTIFY changed)                  // ms (PREVIEW_DELAY; tests: 0)
    // what it shows
    Q_PROPERTY(QString kind READ kind NOTIFY changed)       // loading image text markdown gzip archive folder pdf video audio document workbook slides nothing unreadable locked summary none
    Q_PROPERTY(bool skeleton READ skeleton NOTIFY changed)  // loading for longer than LOADING_GRACE
    Q_PROPERTY(QString name READ name NOTIFY changed)
    Q_PROPERTY(QString itemPath READ itemPath NOTIFY changed) // the item the content is of
    Q_PROPERTY(bool isDir READ isDir NOTIFY changed)
    Q_PROPERTY(QString mime READ mime NOTIFY changed)
    Q_PROPERTY(QString iconName READ iconName NOTIFY changed)
    Q_PROPERTY(QUrl imageSource READ imageSource NOTIFY changed)
    Q_PROPERTY(QSize pixelSize READ pixelSize NOTIFY changed)
    Q_PROPERTY(bool showsPixelSize READ showsPixelSize NOTIFY changed)
    Q_PROPERTY(QString text READ text NOTIFY changed)
    Q_PROPERTY(QString lang READ lang NOTIFY changed)
    Q_PROPERTY(bool textGoesOn READ textGoesOn NOTIFY changed)
    Q_PROPERTY(QUrl baseUrl READ baseUrl NOTIFY changed)   // Markdown's pictures from its own folder
    Q_PROPERTY(QVariantList entries READ entries NOTIFY changed) // folder / archive rows
    Q_PROPERTY(int total READ total NOTIFY changed)
    Q_PROPERTY(int more READ more NOTIFY changed)          // items past the rows (preview.more_items)
    Q_PROPERTY(bool complete READ complete NOTIFY changed) // the archive was read to its end
    Q_PROPERTY(QString listSummary READ listSummary NOTIFY changed) // archive_summary / gzip_summary
    Q_PROPERTY(QString reason READ reason NOTIFY changed)
    Q_PROPERTY(int pages READ pages NOTIFY changed)
    Q_PROPERTY(int page READ page NOTIFY changed)
    Q_PROPERTY(QVariantList details READ details NOTIFY changed) // [{key, label, value, icon, link, calculate}]
    Q_PROPERTY(QString meta READ meta NOTIFY changed)            // Quick Look's line under the name
    Q_PROPERTY(QString folderTotal READ folderTotal NOTIFY changed) // none ask calculating known
    Q_PROPERTY(QVariantMap summary READ summary NOTIFY changed)
    // a .docx / .xlsx / .pptx (office.rs): {blocks:[{type, level, spans:[{text, bold, italic}], text, rows}]},
    // {sheets, sheet, columns, rows, note}, {slides:[{title, lines:[{level, text}]}]}; note: what was left out
    Q_PROPERTY(QVariantMap office READ office NOTIFY changed)

public:
    explicit PreviewController(QObject *parent = nullptr);
    ~PreviewController() override;

    QString path() const { return m_path; }
    void setPath(const QString &path);
    QStringList selection() const { return m_selection; }
    void setSelection(const QStringList &paths);
    QVariantMap fallback() const { return m_fallback; }
    void setFallback(const QVariantMap &f);
    bool active() const { return m_active; }
    void setActive(bool on);
    bool showHidden() const { return m_showHidden; }
    void setShowHidden(bool on);
    bool totalsOnRequest() const { return m_totalsOnRequest; }
    void setTotalsOnRequest(bool on);
    QSize pageTarget() const { return m_pageTarget; }
    void setPageTarget(QSize s);
    int delay() const { return m_timer.interval(); }
    void setDelay(int ms);

    QString kind() const;
    bool skeleton() const { return m_skeleton; }
    QString name() const;
    QString itemPath() const { return m_loaded.facts.path; }
    bool isDir() const { return m_loaded.facts.isDir; }
    QString mime() const;
    QString iconName() const;
    QUrl imageSource() const;
    QSize pixelSize() const { return m_loaded.pixelSize; }
    bool showsPixelSize() const { return m_loaded.showsPixelSize; }
    QString text() const { return m_loaded.text; }
    QString lang() const { return m_loaded.lang; }
    bool textGoesOn() const { return m_loaded.textGoesOn; }
    QUrl baseUrl() const;
    QVariantList entries() const { return m_entries; }
    int total() const;
    int more() const;
    bool complete() const { return m_loaded.archive.complete; }
    QString listSummary() const;
    QString reason() const { return m_loaded.reason; }
    int pages() const { return m_loaded.pages; }
    int page() const { return m_loaded.page; }
    QVariantList details() const;
    QString meta() const;
    QString folderTotal() const;
    QVariantMap summary() const { return m_summary; }
    QVariantMap office() const { return m_office; }

    // the size row's "计算" (pane.rs:860-873, folder_total.rs:67-72)
    Q_INVOKABLE void calculateSize();
    // Quick Look's page keys and buttons (preview.rs:355-367): prev next first last; false at the ends / one page
    Q_INVOKABLE bool turnPage(const QString &turn);
    // a workbook's sheet tab (office.rs:261 show_sheet): read in the background while the current one stays up
    Q_INVOKABLE void showSheet(int index);
    // read the item again (the same name saved again, preview.rs:379, load.rs:980)
    Q_INVOKABLE void reload();
    // the rest of a text file past its head (text.rs reads it as it comes into view): up to `bytes` more
    Q_INVOKABLE void readMore(int bytes = 4 * 1024 * 1024);

Q_SIGNALS:
    void pathChanged();
    void selectionChanged();
    void activeChanged();
    void changed();
    void loaded(); // a read landed (tests)

private:
    void schedule();
    void start();
    void land(quint64 generation, erabu::preview::Loaded loaded);
    void startTotal();
    void stopWork();
    void resetTo(erabu::preview::Kind kind);
    bool summaryMode() const;
    QString scratchFor(quint64 generation);
    void fillOffice();

    QString m_path;
    QStringList m_selection;
    QVariantMap m_fallback;
    bool m_active = false;
    bool m_showHidden = false;
    bool m_totalsOnRequest = true;
    QSize m_pageTarget{1200, 1600};

    QTimer m_timer;
    QTimer m_grace;
    bool m_skeleton = false;
    quint64 m_generation = 0;
    std::shared_ptr<std::atomic_bool> m_cancel;
    std::shared_ptr<std::atomic_bool> m_totalCancel;
    erabu::preview::Loaded m_loaded;
    QString m_shownPath; // the item m_loaded is of (or being read)
    QDateTime m_shownModified;
    qint64 m_shownSize = -1;
    QVariantList m_entries;
    erabu::preview::FolderTotal m_total = erabu::preview::FolderTotal::None;
    qint64 m_totalBytes = 0;
    QVariantMap m_summary;
    QVariantMap m_office;
    std::unique_ptr<QTemporaryDir> m_scratch;
    bool m_readingMore = false;
};
