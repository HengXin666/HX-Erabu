// The search box's query as Arke reads it (core/src/index_query.rs; docs/arke-parity/pathbar-toolbar.md, section S)
// and the subfolder search walking a folder tree for it (core/src/search.rs): terms, ext: / *.x / wildcards, size:,
// dm:, file: / folder:, type:, hidden items, symbolic links not entered, stale generations dropped
#include "SearchQuery.h"
#include "SubfolderSearch.h"

#include <QDir>
#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>

using namespace erabu;

namespace {

// 2026-11-08 12:00 UTC+8, a Sunday
const SearchClock kClock{1794110400, 8 * 3600};

void touch(const QString &path, int bytes = 0)
{
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(QByteArray(bytes, 'x'));
}

} // namespace

class TstSearchQuery : public QObject
{
    Q_OBJECT
private slots:
    void namesAndTerms()
    {
        const SearchQuery q = SearchQuery::parse(QStringLiteral("rep  2026"), kClock);
        QCOMPARE(q.terms(), (QStringList{"rep", "2026"}));
        QVERIFY(q.nameMatches(QStringLiteral("Report-2026.pdf")));
        QVERIFY(!q.nameMatches(QStringLiteral("Report-2025.pdf")));
        QVERIFY(SearchQuery::parse(QStringLiteral("\"due date\""), kClock).nameMatches(QStringLiteral("the due date.txt")));
        QVERIFY(SearchQuery::parse(QStringLiteral("   "), kClock).isEmpty());
        // an unknown key stays part of the name
        QCOMPARE(SearchQuery::parse(QStringLiteral("foo:bar"), kClock).terms(), QStringList{"foo:bar"});
    }

    void extensionsAndWildcards()
    {
        const SearchQuery ext = SearchQuery::parse(QStringLiteral("ext:pdf,.DOCX"), kClock);
        QVERIFY(ext.accepts(QStringLiteral("a.PDF"), false, 1, 0));
        QVERIFY(ext.accepts(QStringLiteral("b.docx"), false, 1, 0));
        QVERIFY(!ext.accepts(QStringLiteral("c.txt"), false, 1, 0));
        QVERIFY(!ext.accepts(QStringLiteral("x.pdf"), true, 0, 0)); // a folder has no extension
        QVERIFY(SearchQuery::parse(QStringLiteral("*.jpg"), kClock).accepts(QStringLiteral("IMG.JPG"), false, 1, 0));
        const SearchQuery glob = SearchQuery::parse(QStringLiteral("report*"), kClock);
        QVERIFY(glob.accepts(QStringLiteral("Report 1.txt"), false, 1, 0));
        QVERIFY(!glob.accepts(QStringLiteral("my report"), false, 1, 0));
        QVERIFY(SearchQuery::parse(QStringLiteral("??.txt"), kClock).accepts(QStringLiteral("ab.txt"), false, 1, 0));
    }

    void sizes()
    {
        QCOMPARE(SearchQuery::parseSize(QStringLiteral(">10mb")), std::make_pair(quint64(10 * 1024 * 1024 + 1), std::numeric_limits<quint64>::max()));
        QCOMPARE(SearchQuery::parseSize(QStringLiteral("1k..2k")), std::make_pair(quint64(1024), quint64(2048)));
        QCOMPARE(SearchQuery::parseSize(QStringLiteral("empty")), std::make_pair(quint64(0), quint64(0)));
        QCOMPARE(SearchQuery::parseSize(QStringLiteral("<=1.5kb")), std::make_pair(quint64(0), quint64(1536)));
        QVERIFY(!SearchQuery::parseSize(QStringLiteral("big")));
        const SearchQuery q = SearchQuery::parse(QStringLiteral("size:>1kb"), kClock);
        QVERIFY(q.accepts(QStringLiteral("a"), false, 2000, 0));
        QVERIFY(!q.accepts(QStringLiteral("a"), false, 1000, 0));
        QVERIFY(!q.accepts(QStringLiteral("d"), true, 5000, 0)); // size means files (index_query.rs:306)
    }

    void dates()
    {
        const qint64 day = 86400, offset = 8 * 3600;
        const qint64 today = (kClock.now + offset) / day * day - offset; // local midnight
        QCOMPARE(SearchQuery::parseDate(QStringLiteral("today"), kClock), std::make_pair(today, today + day));
        QCOMPARE(SearchQuery::parseDate(QStringLiteral("今天"), kClock), std::make_pair(today, today + day));
        QCOMPARE(SearchQuery::parseDate(QStringLiteral("yesterday"), kClock), std::make_pair(today - day, today));
        // weeks start on Monday: 2026-11-08 is a Sunday, its week began on the 2nd
        QCOMPARE(SearchQuery::parseDate(QStringLiteral("本周"), kClock)->first, today - 6 * day);
        QCOMPARE(SearchQuery::parseDate(QStringLiteral("7d"), kClock)->first, kClock.now - 7 * day);
        const auto nov = SearchQuery::parseDate(QStringLiteral("2026-11"), kClock);
        QVERIFY(nov && nov->first <= today && nov->second > today);
        QVERIFY(SearchQuery::parseDate(QStringLiteral(">2026-01-01"), kClock));
        QVERIFY(!SearchQuery::parseDate(QStringLiteral("someday"), kClock));
        const SearchQuery q = SearchQuery::parse(QStringLiteral("dm:today"), kClock);
        QVERIFY(q.accepts(QStringLiteral("a"), false, 0, kClock.now));
        QVERIFY(!q.accepts(QStringLiteral("a"), false, 0, kClock.now - 2 * day));
        QVERIFY(!q.accepts(QStringLiteral("a"), false, 0, 0)); // unknown date
    }

    void kindsAndTypes()
    {
        QVERIFY(!SearchQuery::parse(QStringLiteral("folder:"), kClock).accepts(QStringLiteral("a.txt"), false, 0, 0));
        QVERIFY(SearchQuery::parse(QStringLiteral("folder:"), kClock).accepts(QStringLiteral("a"), true, 0, 0));
        QVERIFY(!SearchQuery::parse(QStringLiteral("file:"), kClock).accepts(QStringLiteral("a"), true, 0, 0));
        const SearchQuery img = SearchQuery::parse(QStringLiteral("type:image"), kClock);
        QVERIFY(img.accepts(QStringLiteral("a.png"), false, 1, 0));
        QVERIFY(!img.accepts(QStringLiteral("a.mp3"), false, 1, 0));
        QVERIFY(!img.accepts(QStringLiteral("pics"), true, 0, 0));
        const SearchQuery two = SearchQuery::parse(QStringLiteral("type:folder,document"), kClock);
        QVERIFY(two.accepts(QStringLiteral("pics"), true, 0, 0));
        QVERIFY(two.accepts(QStringLiteral("a.pdf"), false, 1, 0));
        QVERIFY(!two.accepts(QStringLiteral("a.zip"), false, 1, 0));
        // an unknown type is no filter: the term is part of the name
        QCOMPARE(SearchQuery::parse(QStringLiteral("type:nope"), kClock).terms(), QStringList{"type:nope"});
    }

    void walksSubfolders()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString root = dir.path();
        touch(root + QStringLiteral("/report-a.txt"));
        touch(root + QStringLiteral("/sub/report-b.txt"), 2048);
        touch(root + QStringLiteral("/sub/deep/Report-c.pdf"));
        touch(root + QStringLiteral("/.hidden/report-d.txt"));
        touch(root + QStringLiteral("/other.txt"));
        QVERIFY(QFile::link(root + QStringLiteral("/sub"), root + QStringLiteral("/loop")));

        SubfolderSearch s;
        QList<SearchHit> hits;
        connect(&s, &SubfolderSearch::found, this, [&](quint64, const QList<SearchHit> &h) { hits += h; });
        QSignalSpy done(&s, &SubfolderSearch::done);
        s.start(root, false, QStringLiteral("report"));
        QVERIFY(done.wait(5000));
        QStringList names;
        for (const SearchHit &h : hits)
            names.append(h.name);
        names.sort();
        // not the hidden folder's, and the link to sub/ is not entered (it would find report-b twice)
        QCOMPARE(names, (QStringList{"Report-c.pdf", "report-a.txt", "report-b.txt"}));
        for (const SearchHit &h : hits)
            if (h.name == QLatin1String("Report-c.pdf"))
                QCOMPARE(h.location, QStringLiteral("sub/deep"));

        hits.clear();
        done.clear();
        s.start(root, true, QStringLiteral("report size:>1kb"));
        QVERIFY(done.wait(5000));
        QCOMPARE(hits.size(), 1);
        QCOMPARE(hits.constFirst().name, QStringLiteral("report-b.txt"));

        hits.clear();
        done.clear();
        s.start(root, true, QStringLiteral("report"));
        QVERIFY(done.wait(5000));
        QCOMPARE(hits.size(), 4); // the hidden one too
    }

    void aNewStartDropsTheOldWalk()
    {
        QTemporaryDir dir;
        for (int i = 0; i < 200; ++i)
            touch(dir.filePath(QStringLiteral("d%1/f%1.txt").arg(i)));
        SubfolderSearch s;
        quint64 last = 0;
        int stale = 0;
        connect(&s, &SubfolderSearch::found, this, [&](quint64 gen, const QList<SearchHit> &) { stale += gen != last; });
        QSignalSpy done(&s, &SubfolderSearch::done);
        s.start(dir.path(), false, QStringLiteral("f"));
        last = s.start(dir.path(), false, QStringLiteral("f1"));
        QTRY_VERIFY_WITH_TIMEOUT(!done.isEmpty() && done.constLast().at(0).toULongLong() == last, 5000);
        QCOMPARE(stale, 0);
        QVERIFY(!s.running());
        // a folder that is not there: done, failed
        done.clear();
        s.start(dir.filePath(QStringLiteral("nope")), false, QStringLiteral("x"));
        QVERIFY(done.wait(5000));
        QCOMPARE(done.constLast().at(2).toBool(), true);
    }

    void stopEndsAWalkOnASlowMount()
    {
        // 2000 entries at 5 ms each (a slow network mount) would walk for 10 s: stopping (the search closed) or the
        // owner going away (the window closed) ends the walker at its next entry, well before that
        QTemporaryDir dir;
        for (int i = 0; i < 40; ++i)
            for (int j = 0; j < 50; ++j)
                touch(dir.filePath(QStringLiteral("d%1/f%2.txt").arg(i).arg(j)));
        SubfolderSearch::setEntryDelayForTests(5000);
        QTRY_COMPARE_WITH_TIMEOUT(SubfolderSearch::liveWalks(), 0, 5000);
        {
            SubfolderSearch s;
            QSignalSpy done(&s, &SubfolderSearch::done);
            s.start(dir.path(), false, QStringLiteral("zzz"));
            QTest::qWait(60);
            QCOMPARE(SubfolderSearch::liveWalks(), 1);
            s.stop();
            QTRY_COMPARE_WITH_TIMEOUT(SubfolderSearch::liveWalks(), 0, 1000);
            QVERIFY(done.isEmpty()); // a stopped walk reports nothing
        }
        {
            auto *s = new SubfolderSearch;
            s->start(dir.path(), false, QStringLiteral("zzz"));
            QTest::qWait(60);
            delete s; // waits a moment for the walker, which sees `cancel` at its next entry
            QTRY_COMPARE_WITH_TIMEOUT(SubfolderSearch::liveWalks(), 0, 1000);
        }
        SubfolderSearch::setEntryDelayForTests(0);
    }

    void similarNames()
    {
        // explorer/similar.rs, index_query.rs:1020-1047: letters in order but not as typed; 1-2 ASCII letters stay
        // substrings, so a query of only those has no similar results
        auto sim = [](const char *q, const char *name) {
            return SearchQuery::parse(QString::fromUtf8(q), kClock).similarMatches(QString::fromUtf8(name));
        };
        QVERIFY(sim("rprt", "Report.pdf"));
        QVERIFY(!sim("report", "Report.pdf")); // an exact match is no similar one
        QVERIFY(!sim("rpx", "Report.pdf"));
        QVERIFY(!SearchQuery::parse(QStringLiteral("ab"), kClock).hasSimilar());
        QVERIFY(SearchQuery::parse(QStringLiteral("abc"), kClock).hasSimilar());
        QVERIFY(SearchQuery::parse(QString::fromUtf8("东"), kClock).hasSimilar());
        QVERIFY(sim("rprt pd", "Report.pdf")); // "pd" a substring, "rprt" fuzzy
        QVERIFY(!sim("rprt fd", "Report.pdf"));
        QVERIFY(sim("bgao", "报告.docx")); // in order in the pinyin spelling
        QVERIFY(!sim("bgao", "notes.txt"));
    }

    void chineseNamesMatchByPinyin()
    {
        // Arke core/src/pinyin.rs (#217), filter.rs:506-520: full pinyin and initials, Simplified and Traditional,
        // a character read more than one way, the name as typed still first
        auto m = [](const char *q, const char *name) {
            return SearchQuery::parse(QString::fromUtf8(q), kClock).nameMatches(QString::fromUtf8(name));
        };
        QVERIFY(m("baogao", "报告.docx"));
        QVERIFY(m("bg", "报告.docx"));
        QVERIFY(m("BG", "報告.docx"));
        QVERIFY(m("baogao docx", "年度报告.docx"));
        QVERIFY(m("yinhang", "银行流水.pdf"));
        QVERIFY(m("yinxing", "银行流水.pdf"));
        QVERIFY(m("报告", "报告.docx"));
        QVERIFY(!m("baogao", "報表.docx"));
        QVERIFY(!m("bg", "notes.txt"));
        // every term in the same spelling (pinyin.rs:284 `name_score` tries the pattern per spelling)
        QVERIFY(!m("baogao ndb", "年度报告.docx"));
        QVERIFY(m("nd bg", "年度报告.docx"));
    }
};

QTEST_GUILESS_MAIN(TstSearchQuery)
#include "tst_searchquery.moc"
