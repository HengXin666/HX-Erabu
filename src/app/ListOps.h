// What the file list's views work out that is not drawing (QML singleton ListOps, stateless): the marquee's
// selection (Arke crates/app/src/explorer/marquee/drawn.rs:316-361 select_hits, marquee_selection), the rows a box
// reaches (drawn.rs:404-412 lines_between) and the groups' rows. Unit tested in tst_listops.
#pragma once

#include <QObject>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

namespace erabu {

class ListOps : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
public:
    using QObject::QObject;

    // the selection a marquee makes: `base` (the selection before it, kept with Ctrl) plus what the box reaches, or
    // with `toggle` (Ctrl, #1950) `base` with each row in the box flipped; worked out from base every time, so a row
    // the box leaves goes back to how it was. Rows sorted, each once
    Q_INVOKABLE static QVariantList marqueeSelection(const QVariantList &base, const QVariantList &hits, bool toggle);
    // the lines of `height` between top and bottom (from where the first starts), at most `count` of them
    Q_INVOKABLE static QVariantList linesBetween(double top, double bottom, double height, int count);
    // rows whose [top, top + height) span reaches into [top, bottom]: `tops` are the rows' tops in order
    Q_INVOKABLE static QVariantList rowsBetween(const QVariantList &tops, double height, double top, double bottom);
    // the tops of rows `height` tall where each new value of `groups` starts with a heading `headingHeight` tall
    Q_INVOKABLE static QVariantList rowTops(const QVariantList &groups, double height, double headingHeight,
                                            const QStringList &collapsed = {});
    // the rows of the group row `row` is in, and the number of them (groups are runs of one value)
    Q_INVOKABLE static QVariantList groupRows(const QVariantList &groups, int row);
};

} // namespace erabu
