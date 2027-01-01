#include "UserPlaces.h"

#include <QDateTime>
#include <QStandardPaths>
#include <QUrl>
#include <QXmlStreamReader>
#include <QXmlStreamWriter>

#include <vector>

namespace erabu {

struct UserPlaces::Node
{
    enum Kind { Element, Text, Cdata, Comment, Dtd, Pi };
    Kind kind = Element;
    QString name; // an element's qualified name (bookmark:icon), a PI's target
    QString text; // text, comment, DTD, a PI's data
    QXmlStreamAttributes attributes;
    std::vector<std::shared_ptr<Node>> children;

    std::shared_ptr<Node> clone() const
    {
        auto n = std::make_shared<Node>(*this);
        for (auto &c : n->children)
            c = c->clone();
        return n;
    }
    Node *child(const QString &element) const
    {
        for (const auto &c : children)
            if (c->kind == Element && c->name == element)
                return c.get();
        return nullptr;
    }
    QString attr(const QString &a) const { return attributes.value(a).toString(); }
    void setAttr(const QString &a, const QString &v)
    {
        QXmlStreamAttributes out;
        bool set = false;
        for (const QXmlStreamAttribute &x : std::as_const(attributes)) {
            if (x.qualifiedName() == a) {
                out.append(a, v);
                set = true;
            } else {
                out.append(x);
            }
        }
        if (!set)
            out.append(a, v);
        attributes = out;
    }
    QString textOf() const
    {
        QString t;
        for (const auto &c : children)
            if (c->kind == Text || c->kind == Cdata)
                t += c->text;
        return t;
    }
    void setText(const QString &t)
    {
        children.clear();
        auto n = std::make_shared<Node>();
        n->kind = Text;
        n->text = t;
        children.push_back(n);
    }
    Node *addElement(const QString &element)
    {
        auto n = std::make_shared<Node>();
        n->name = element;
        children.push_back(n);
        return n.get();
    }
    // the <metadata owner=...> of an entry's <info>; made when `create`
    Node *metadata(const QString &owner, bool create)
    {
        Node *info = child(QStringLiteral("info"));
        if (!info) {
            if (!create)
                return nullptr;
            info = addElement(QStringLiteral("info"));
        }
        for (const auto &c : info->children)
            if (c->kind == Element && c->name == QLatin1String("metadata") && c->attr(QStringLiteral("owner")) == owner)
                return c.get();
        if (!create)
            return nullptr;
        Node *m = info->addElement(QStringLiteral("metadata"));
        m->setAttr(QStringLiteral("owner"), owner);
        return m;
    }
};

namespace {

const QString kdeOwner = QStringLiteral("http://www.kde.org");
const QString fdoOwner = QStringLiteral("http://freedesktop.org");

using NodePtr = std::shared_ptr<UserPlaces::Node>;

void write(QXmlStreamWriter &w, const UserPlaces::Node &n)
{
    using N = UserPlaces::Node;
    switch (n.kind) {
    case N::Element:
        w.writeStartElement(n.name);
        w.writeAttributes(n.attributes);
        for (const auto &c : n.children)
            write(w, *c);
        w.writeEndElement();
        break;
    case N::Text:
        w.writeCharacters(n.text);
        break;
    case N::Cdata:
        w.writeCDATA(n.text);
        break;
    case N::Comment:
        w.writeComment(n.text);
        break;
    case N::Dtd:
        w.writeDTD(n.text);
        break;
    case N::Pi:
        w.writeProcessingInstruction(n.name, n.text);
        break;
    }
}

bool isEntry(const UserPlaces::Node &n)
{
    if (n.kind != UserPlaces::Node::Element)
        return false;
    if (n.name == QLatin1String("bookmark"))
        return true;
    if (n.name != QLatin1String("separator"))
        return false;
    // a <separator> is a device only with a UDI
    UserPlaces::Node &m = const_cast<UserPlaces::Node &>(n);
    const UserPlaces::Node *kde = m.metadata(kdeOwner, false);
    return kde && kde->child(QStringLiteral("UDI"));
}

UserPlaces::Entry entryOf(UserPlaces::Node &n)
{
    UserPlaces::Entry e;
    e.device = n.name == QLatin1String("separator");
    e.href = n.attr(QStringLiteral("href"));
    if (const UserPlaces::Node *t = n.child(QStringLiteral("title")))
        e.title = t->textOf();
    if (const UserPlaces::Node *fdo = n.metadata(fdoOwner, false))
        if (const UserPlaces::Node *icon = fdo->child(QStringLiteral("bookmark:icon")))
            e.icon = icon->attr(QStringLiteral("name"));
    if (const UserPlaces::Node *kde = n.metadata(kdeOwner, false)) {
        const auto text = [kde](const char *name) {
            const UserPlaces::Node *c = kde->child(QLatin1String(name));
            return c ? c->textOf().trimmed() : QString();
        };
        e.id = text("ID");
        e.udi = text("UDI");
        e.uuid = text("uuid");
        e.onlyInApp = text("OnlyInApp");
        e.system = text("isSystemItem") == QLatin1String("true");
        e.hidden = text("IsHidden") == QLatin1String("true");
    }
    return e;
}

void setKde(UserPlaces::Node &n, const QString &key, const QString &value)
{
    UserPlaces::Node *kde = n.metadata(kdeOwner, true);
    UserPlaces::Node *c = kde->child(key);
    if (!c)
        c = kde->addElement(key);
    c->setText(value);
}

} // namespace

QString UserPlaces::Entry::localPath() const
{
    if (device || !href.startsWith(QLatin1String("file:")))
        return {};
    const QUrl url(href);
    if (!url.isLocalFile())
        return {};
    QString p = url.toLocalFile();
    while (p.size() > 1 && p.endsWith(QLatin1Char('/')))
        p.chop(1);
    return p;
}

bool UserPlaces::Entry::isRemote() const
{
    static const QStringList schemes = {
        QStringLiteral("smb"),    QStringLiteral("sftp"),    QStringLiteral("ssh"),  QStringLiteral("fish"),
        QStringLiteral("ftp"),    QStringLiteral("ftps"),    QStringLiteral("webdav"), QStringLiteral("webdavs"),
        QStringLiteral("dav"),    QStringLiteral("davs"),    QStringLiteral("nfs"),  QStringLiteral("afp")};
    return !device && schemes.contains(QUrl(href).scheme());
}

UserPlaces::UserPlaces()
    : m_root(std::make_shared<Node>()), m_now([] { return QDateTime::currentSecsSinceEpoch(); })
{
}

UserPlaces::~UserPlaces() = default;

UserPlaces::UserPlaces(const UserPlaces &other)
    : m_root(other.m_root->clone()), m_now(other.m_now), m_idCount(other.m_idCount)
{
}

UserPlaces &UserPlaces::operator=(const UserPlaces &other)
{
    if (this != &other) {
        m_root = other.m_root->clone();
        m_now = other.m_now;
        m_idCount = other.m_idCount;
    }
    return *this;
}

void UserPlaces::setClock(std::function<qint64()> secondsNow)
{
    m_now = std::move(secondsNow);
}

QString UserPlaces::defaultFile()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/user-places.xbel");
}

bool UserPlaces::parse(const QByteArray &xml)
{
    auto root = std::make_shared<Node>();
    std::vector<Node *> open{root.get()};
    QXmlStreamReader r(xml);
    r.setNamespaceProcessing(false);
    while (!r.atEnd()) {
        switch (r.readNext()) {
        case QXmlStreamReader::StartElement: {
            Node *n = open.back()->addElement(r.qualifiedName().toString());
            n->attributes = r.attributes();
            // xmlns declarations are not attributes to the reader: put them back
            for (const QXmlStreamNamespaceDeclaration &d : r.namespaceDeclarations()) {
                const QString a = d.prefix().isEmpty() ? QStringLiteral("xmlns") : QStringLiteral("xmlns:") + d.prefix().toString();
                if (!n->attributes.hasAttribute(a))
                    n->attributes.append(a, d.namespaceUri().toString());
            }
            open.push_back(n);
            break;
        }
        case QXmlStreamReader::EndElement:
            if (open.size() > 1)
                open.pop_back();
            break;
        case QXmlStreamReader::Characters: {
            if (r.isWhitespace() && !r.isCDATA())
                break; // the indentation; written anew
            auto n = std::make_shared<Node>();
            n->kind = r.isCDATA() ? Node::Cdata : Node::Text;
            n->text = r.text().toString();
            open.back()->children.push_back(n);
            break;
        }
        case QXmlStreamReader::Comment: {
            auto n = std::make_shared<Node>();
            n->kind = Node::Comment;
            n->text = r.text().toString();
            open.back()->children.push_back(n);
            break;
        }
        case QXmlStreamReader::DTD: {
            auto n = std::make_shared<Node>();
            n->kind = Node::Dtd;
            // the reader hands the DTD over with the line breaks before it, which the writer adds again: trimmed, or
            // every save would add a blank line
            n->text = r.text().toString().trimmed();
            open.back()->children.push_back(n);
            break;
        }
        case QXmlStreamReader::ProcessingInstruction: {
            auto n = std::make_shared<Node>();
            n->kind = Node::Pi;
            n->name = r.processingInstructionTarget().toString();
            n->text = r.processingInstructionData().toString();
            open.back()->children.push_back(n);
            break;
        }
        default:
            break;
        }
    }
    if (r.hasError() && r.error() != QXmlStreamReader::PrematureEndOfDocumentError) {
        m_root = std::make_shared<Node>();
        return false;
    }
    m_root = root;
    if (xml.trimmed().isEmpty())
        return true;
    return xbel() != nullptr;
}

UserPlaces::Node *UserPlaces::xbel() const
{
    return m_root->child(QStringLiteral("xbel"));
}

QByteArray UserPlaces::toXml() const
{
    QByteArray out;
    QXmlStreamWriter w(&out);
    w.setAutoFormatting(true);
    w.setAutoFormattingIndent(1);
    w.writeStartDocument();
    bool dtd = false;
    for (const auto &c : m_root->children)
        dtd = dtd || c->kind == Node::Dtd;
    if (!dtd)
        w.writeDTD(QStringLiteral("<!DOCTYPE xbel>"));
    if (!xbel()) {
        // an empty file: a fresh <xbel> as KDE starts one
        w.writeStartElement(QStringLiteral("xbel"));
        w.writeAttribute(QStringLiteral("xmlns:bookmark"), QStringLiteral("http://www.freedesktop.org/standards/desktop-bookmarks"));
        w.writeAttribute(QStringLiteral("xmlns:kdepriv"), QStringLiteral("http://www.kde.org/kdepriv"));
        w.writeAttribute(QStringLiteral("xmlns:mime"), QStringLiteral("http://www.freedesktop.org/standards/shared-mime-info"));
        w.writeEndElement();
    }
    for (const auto &c : m_root->children)
        write(w, *c);
    w.writeEndDocument();
    return out;
}

QList<UserPlaces::Node *> UserPlaces::entryNodes() const
{
    QList<Node *> out;
    if (Node *x = xbel())
        for (const auto &c : x->children)
            if (isEntry(*c))
                out.append(c.get());
    return out;
}

QList<UserPlaces::Entry> UserPlaces::entries() const
{
    QList<Entry> out;
    for (Node *n : entryNodes())
        out.append(entryOf(*n));
    return out;
}

int UserPlaces::indexOfHref(const QString &href) const
{
    const QList<Entry> all = entries();
    for (int i = 0; i < all.size(); ++i)
        if (!all[i].device && all[i].href == href)
            return i;
    return -1;
}

int UserPlaces::indexOfDevice(const QString &udi) const
{
    const QList<Entry> all = entries();
    for (int i = 0; i < all.size(); ++i)
        if (all[i].device && all[i].udi == udi)
            return i;
    return -1;
}

bool UserPlaces::add(const QString &href, const QString &title, const QString &icon, int before)
{
    if (href.isEmpty() || indexOfHref(href) >= 0)
        return false;
    if (!xbel()) {
        Node *x = m_root->addElement(QStringLiteral("xbel"));
        x->setAttr(QStringLiteral("xmlns:bookmark"), QStringLiteral("http://www.freedesktop.org/standards/desktop-bookmarks"));
        x->setAttr(QStringLiteral("xmlns:kdepriv"), QStringLiteral("http://www.kde.org/kdepriv"));
        x->setAttr(QStringLiteral("xmlns:mime"), QStringLiteral("http://www.freedesktop.org/standards/shared-mime-info"));
    }
    auto n = std::make_shared<Node>();
    n->name = QStringLiteral("bookmark");
    n->setAttr(QStringLiteral("href"), href);
    n->addElement(QStringLiteral("title"))->setText(title);
    Node *fdo = n->metadata(fdoOwner, true);
    fdo->addElement(QStringLiteral("bookmark:icon"))->setAttr(QStringLiteral("name"), icon.isEmpty() ? QStringLiteral("inode-directory") : icon);
    setKde(*n, QStringLiteral("ID"), QStringLiteral("%1/%2").arg(m_now()).arg(m_idCount++));

    Node *x = xbel();
    const QList<Node *> nodes = entryNodes();
    auto pos = x->children.end();
    if (before >= 0 && before < nodes.size()) {
        for (auto it = x->children.begin(); it != x->children.end(); ++it)
            if (it->get() == nodes[before]) {
                pos = it;
                break;
            }
    } else {
        // after the last bookmark
        for (auto it = x->children.begin(); it != x->children.end(); ++it)
            if ((*it)->kind == Node::Element && (*it)->name == QLatin1String("bookmark"))
                pos = it + 1;
    }
    x->children.insert(pos, n);
    return true;
}

bool UserPlaces::remove(const QString &href)
{
    const int i = indexOfHref(href);
    if (i < 0)
        return false;
    Node *n = entryNodes().at(i);
    if (entryOf(*n).system) {
        setKde(*n, QStringLiteral("IsHidden"), QStringLiteral("true"));
        return true;
    }
    Node *x = xbel();
    for (auto it = x->children.begin(); it != x->children.end(); ++it)
        if (it->get() == n) {
            x->children.erase(it);
            return true;
        }
    return false;
}

bool UserPlaces::rename(const QString &href, const QString &title)
{
    const int i = indexOfHref(href);
    if (i < 0)
        return false;
    Node *n = entryNodes().at(i);
    Node *t = n->child(QStringLiteral("title"));
    if (!t) {
        auto tn = std::make_shared<Node>();
        tn->name = QStringLiteral("title");
        n->children.insert(n->children.begin(), tn);
        t = tn.get();
    }
    t->setText(title);
    return true;
}

bool UserPlaces::setIcon(const QString &href, const QString &icon)
{
    const int i = indexOfHref(href);
    if (i < 0)
        return false;
    Node *fdo = entryNodes().at(i)->metadata(fdoOwner, true);
    Node *c = fdo->child(QStringLiteral("bookmark:icon"));
    if (!c)
        c = fdo->addElement(QStringLiteral("bookmark:icon"));
    c->setAttr(QStringLiteral("name"), icon);
    return true;
}

bool UserPlaces::setHidden(const QString &hrefOrUdi, bool hidden)
{
    int i = indexOfHref(hrefOrUdi);
    if (i < 0)
        i = indexOfDevice(hrefOrUdi);
    if (i < 0)
        return false;
    setKde(*entryNodes().at(i), QStringLiteral("IsHidden"), hidden ? QStringLiteral("true") : QStringLiteral("false"));
    return true;
}

bool UserPlaces::move(const QString &href, int before)
{
    const int from = indexOfHref(href);
    if (from < 0)
        return false;
    const QList<Node *> nodes = entryNodes();
    Node *n = nodes[from];
    Node *target = before >= 0 && before < nodes.size() ? nodes[before] : nullptr;
    if (target == n)
        return true;
    Node *x = xbel();
    NodePtr keep;
    for (auto it = x->children.begin(); it != x->children.end(); ++it)
        if (it->get() == n) {
            keep = *it;
            x->children.erase(it);
            break;
        }
    auto pos = x->children.end();
    if (target) {
        for (auto it = x->children.begin(); it != x->children.end(); ++it)
            if (it->get() == target) {
                pos = it;
                break;
            }
    } else {
        // after the last entry
        for (auto it = x->children.begin(); it != x->children.end(); ++it)
            if (isEntry(**it))
                pos = it + 1;
    }
    x->children.insert(pos, keep);
    return true;
}

QString placesHrefOf(const QString &path)
{
    return QString::fromUtf8(QUrl::fromLocalFile(path).toEncoded());
}

} // namespace erabu
