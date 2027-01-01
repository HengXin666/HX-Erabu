// KDE's places file, ~/.local/share/user-places.xbel: the list Dolphin's and the KDE file dialog's Places panel show,
// read and changed here so the sidebar shows what Dolphin shows and Dolphin sees what the sidebar changes (the owner's
// own feature, docs/arke-parity/sidebar.md "Dolphin 同步"). Arke keeps its favorites in its own settings and reads
// no KDE places file; this is the one place HX-Erabu departs from it on purpose.
//
// The file is XBEL: <bookmark href=...> with a <title>, an icon (<bookmark:icon name=...> in the freedesktop
// metadata) and KDE's own metadata (<ID>, <isSystemItem>, <IsHidden>, <OnlyInApp>); <separator> elements with a
// <UDI> are the devices Solid listed, kept so their IsHidden sticks. Everything the file holds is kept as it was
// read: an edit changes only the element it is about, and the rest (unknown metadata, the group states) is written
// back untouched, so Dolphin reads its own file again
#pragma once

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QXmlStreamAttributes>

#include <functional>
#include <memory>

namespace erabu {

class UserPlaces
{
public:
    struct Entry
    {
        bool device = false; // a <separator> with a UDI (a device Solid listed), else a <bookmark>
        QString href;        // file:///home/hx/Loli, remote:/, trash:/, sftp://nas/; empty for a device
        QString title;
        QString icon;        // freedesktop icon name or an absolute picture path; may be empty
        QString id;          // KDE's <ID>
        QString udi;         // a device's /org/freedesktop/UDisks2/block_devices/sda1
        QString uuid;        // a device's file system UUID
        QString onlyInApp;   // shown only in that program when set
        bool system = false; // <isSystemItem>: KDE made it (Home, Desktop, Trash, the devices)
        bool hidden = false; // <IsHidden>
        // a local folder: the path of a file:// href, else empty
        QString localPath() const;
        // whether it is the place of a network folder Dolphin's "Add Network Folder" made (smb, sftp, ftp, webdav...)
        bool isRemote() const;
    };

    UserPlaces();
    ~UserPlaces();
    UserPlaces(const UserPlaces &other);
    UserPlaces &operator=(const UserPlaces &other);

    // false (and an empty list) when the text is not XBEL; a missing file is an empty list
    bool parse(const QByteArray &xml);
    QByteArray toXml() const;

    // the bookmarks and devices in the file's order
    QList<Entry> entries() const;
    int indexOfHref(const QString &href) const;   // among entries(); -1 when none
    int indexOfDevice(const QString &udi) const;  // -1 when none

    // a new bookmark, before the entry at `before` (entries() index; -1 or past the end: after the last bookmark,
    // as Dolphin's "Add to Places" does). False when the href is there already. ID as KDE makes them: the time and
    // a count (<seconds since 1970>/<n>)
    bool add(const QString &href, const QString &title, const QString &icon, int before = -1);
    // removes the bookmark; a system item is hidden instead, as Dolphin can only hide those
    bool remove(const QString &href);
    bool rename(const QString &href, const QString &title);
    bool setIcon(const QString &href, const QString &icon);
    // a bookmark's IsHidden, or (udi) a device's
    bool setHidden(const QString &hrefOrUdi, bool hidden);
    // moves the bookmark to stand before the entry at `before` (entries() index, as counted before the move;
    // -1: last)
    bool move(const QString &href, int before);

    void setClock(std::function<qint64()> secondsNow); // tests
    static QString defaultFile(); // $XDG_DATA_HOME/user-places.xbel

    struct Node;

private:
    std::shared_ptr<Node> m_root; // the document's children: DTD, the <xbel> element...
    std::function<qint64()> m_now;
    int m_idCount = 0;
    Node *xbel() const;
    QList<Node *> entryNodes() const;
};

// what a file:// href names, and the href of a local path (%-escaped as KDE writes them)
QString placesHrefOf(const QString &path);

} // namespace erabu
