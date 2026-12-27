// PickRequest parsing from portal options, filters, and the extension a save name gets
#include "FileFilter.h"
#include "NaturalSort.h"
#include "PickRequest.h"

#include <QTest>

using namespace erabu;

namespace {

QVariant filter(const QString &name, const QList<QPair<uint, QString>> &pats)
{
    QVariantList p;
    for (const auto &[k, v] : pats)
        p.append(QVariant(QVariantList{k, v}));
    return QVariantList{name, QVariant(p)};
}

} // namespace

class TstRequest : public QObject
{
    Q_OBJECT
private slots:
    void parsesOpenOptions()
    {
        const QVariantMap o{
            {QStringLiteral("multiple"), true},
            {QStringLiteral("accept_label"), QStringLiteral("_Upload")},
            {QStringLiteral("filters"), QVariantList{filter(QStringLiteral("Images"), {{0, QStringLiteral("*.png")}, {1, QStringLiteral("image/jpeg")}}),
                                                     filter(QStringLiteral("All"), {{0, QStringLiteral("*")}})}},
            {QStringLiteral("current_filter"), filter(QStringLiteral("All"), {{0, QStringLiteral("*")}})},
            {QStringLiteral("current_folder"), QByteArray("/tmp/x\0", 7)},
            {QStringLiteral("choices"), QVariantList{QVariant(QVariantList{QStringLiteral("enc"), QStringLiteral("Encoding"),
                                                                           QVariantList{QVariant(QVariantList{QStringLiteral("u8"), QStringLiteral("UTF-8")})},
                                                                           QStringLiteral("missing")}),
                                                     QVariant(QVariantList{QStringLiteral("ro"), QStringLiteral("Read only"), QVariantList{}, QStringLiteral("true")})}},
        };
        const PickRequest r = PickRequest::fromOptions(PickMode::Open, QStringLiteral("firefox"), QStringLiteral("x11:1a"),
                                                       QStringLiteral("Open"), o);
        QVERIFY(r.multiple);
        QVERIFY(!r.directory);
        QCOMPARE(r.acceptLabel, QStringLiteral("_Upload"));
        QCOMPARE(r.filters.size(), 2);
        QCOMPARE(r.currentFilter, 1);
        QCOMPARE(r.currentFolder, QStringLiteral("/tmp/x"));
        QCOMPARE(pathFromBytes(QByteArray("\0\0\0\0/tmp/ab\0", 12)), QStringLiteral("/tmp/ab"));
        QCOMPARE(r.choices.size(), 2);
        QCOMPARE(r.choices[0].selected, QStringLiteral("u8")); // unknown initial falls back to the first option
        QVERIFY(r.choices[1].isCheckbox());
        QCOMPARE(r.choices[1].selected, QStringLiteral("true"));
    }

    void currentFilterOutsideListIsPrepended()
    {
        const QVariantMap o{{QStringLiteral("current_filter"), filter(QStringLiteral("Text"), {{0, QStringLiteral("*.txt")}})}};
        const PickRequest r = PickRequest::fromOptions(PickMode::Open, {}, {}, {}, o);
        QCOMPARE(r.filters.size(), 1);
        QCOMPARE(r.currentFilter, 0);
    }

    void saveTakesCurrentFile()
    {
        const QVariantMap o{{QStringLiteral("current_file"), QByteArray("/home/a/doc/report.pdf\0", 23)}};
        const PickRequest r = PickRequest::fromOptions(PickMode::Save, {}, {}, {}, o);
        QCOMPARE(r.currentFolder, QStringLiteral("/home/a/doc"));
        QCOMPARE(r.currentName, QStringLiteral("report.pdf"));
        QVERIFY(!r.multiple);
    }

    void saveFilesIsDirectory()
    {
        const QVariantMap o{{QStringLiteral("files"), QVariantList{QByteArray("a.txt\0", 6), QByteArray("b.txt\0", 6)}}};
        const PickRequest r = PickRequest::fromOptions(PickMode::SaveFiles, {}, {}, {}, o);
        QVERIFY(r.directory);
        QCOMPARE(r.files, (QStringList{QStringLiteral("a.txt"), QStringLiteral("b.txt")}));
    }

    void filterMatching()
    {
        const FileFilter f = FileFilter::fromPlain(filter(QStringLiteral("Img"), {{0, QStringLiteral("*.png")}, {1, QStringLiteral("image/jpeg")}}));
        QVERIFY(f.matches(QStringLiteral("A.PNG"), QStringLiteral("image/png")));
        QVERIFY(f.matches(QStringLiteral("a.jpeg"), QStringLiteral("image/jpeg")));
        QVERIFY(!f.matches(QStringLiteral("a.gif"), QStringLiteral("image/gif")));
        const FileFilter any = FileFilter::fromPlain(filter(QStringLiteral("Img"), {{1, QStringLiteral("image/*")}}));
        QVERIFY(FilterMatcher(any).matches(QStringLiteral("a.gif"), QStringLiteral("image/gif")));
        QVERIFY(!FilterMatcher(any).matches(QStringLiteral("a.txt"), QStringLiteral("text/plain")));
        const FileFilter text = FileFilter::fromPlain(filter(QStringLiteral("T"), {{1, QStringLiteral("text/plain")}}));
        QVERIFY(text.matches(QStringLiteral("a.cpp"), QStringLiteral("text/x-c++src"))); // inherits text/plain
        QVERIFY(FilterMatcher().acceptsAll());
        QCOMPARE(f.toPlain(), filter(QStringLiteral("Img"), {{0, QStringLiteral("*.png")}, {1, QStringLiteral("image/jpeg")}}));
    }

    void saveNameGetsExtension()
    {
        const FileFilter png = FileFilter::fromPlain(filter(QStringLiteral("P"), {{0, QStringLiteral("*.png")}}));
        QCOMPARE(withFilterExtension(QStringLiteral("shot"), png), QStringLiteral("shot.png"));
        QCOMPARE(withFilterExtension(QStringLiteral("shot.jpg"), png), QStringLiteral("shot.jpg"));
        const FileFilter pdf = FileFilter::fromPlain(filter(QStringLiteral("P"), {{1, QStringLiteral("application/pdf")}}));
        QCOMPARE(withFilterExtension(QStringLiteral("doc"), pdf), QStringLiteral("doc.pdf"));
        const FileFilter all = FileFilter::fromPlain(filter(QStringLiteral("A"), {{0, QStringLiteral("*")}}));
        QCOMPARE(withFilterExtension(QStringLiteral("doc"), all), QStringLiteral("doc"));
    }

    void naturalOrder()
    {
        QVERIFY(naturalCompare(QStringLiteral("ep2"), QStringLiteral("ep10")) < 0);
        QVERIFY(naturalCompare(QStringLiteral("Apple"), QStringLiteral("banana")) < 0);
        QVERIFY(naturalCompare(QStringLiteral("a01"), QStringLiteral("a1")) != 0);
        QCOMPARE(naturalCompare(QStringLiteral("x"), QStringLiteral("x")), 0);
    }
};

QTEST_GUILESS_MAIN(TstRequest)
#include "tst_request.moc"
