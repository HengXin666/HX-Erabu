// The tags an item carries and the color each tag has, as Arke reads them on Linux (crates/core/src/tags.rs,
// crates/platform/src/linux/tag_mark.rs): the names come from the item's `user.xdg.tags` attribute, which Dolphin
// and other Linux programs write too (names separated by commas); a name is cleaned as Arke's clean_name does and a
// tag is found by its name case-insensitively. A tag seen for the first time takes Arke's next_color (the color of
// the set the fewest tags have, the earliest of those); the colors are kept with the window state (ViewStore "tags").
#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QStringList>

namespace erabu {

class TagColors : public QObject
{
    Q_OBJECT
public:
    // Arke's TagColor::SET (tags.rs:60-69), in the order new tags take them
    static const QStringList &set();

    explicit TagColors(QObject *parent = nullptr);

    // the tag names of `path` (lgetxattr user.xdg.tags), cleaned, each once; empty when none or not readable
    static QStringList readNames(const QString &path);
    // tags.rs:145-168 clean_name: no blanks at the ends, one space between words, no comma or double quote
    static QString cleanName(const QString &name);
    static QStringList parseNames(const QByteArray &attribute);

    // the color of `name` ("red" ... "gray", or "#rrggbb"), giving a new one its next_color
    QString colorOf(const QString &name);
    void setColor(const QString &name, const QString &color);
    QJsonObject toJson() const;
    void fromJson(const QJsonObject &o);

signals:
    void changed(); // a tag got a color: save

private:
    QHash<QString, QString> m_colors; // lowercased name -> color
    QHash<QString, QString> m_names;  // lowercased name -> name as first seen
};

} // namespace erabu
