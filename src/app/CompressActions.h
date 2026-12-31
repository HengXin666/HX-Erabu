// Compressing from the file manager (QML singleton Compressor): the context menu rows 压缩为 zip / 压缩为 7z /
// 压缩到… (MenuGroup::Archive, registered into FileActions' table), the jobs (archive::CompressJob) as rows of
// FileActions' task panel with 暂停 / 取消, and what qml/CompressDialog.qml needs: the formats, the proposed name,
// whether a name is taken. A password typed in the dialog can go into the password vault (记入密码本), so opening
// the archive later needs no typing.
#pragma once

#include "archive/ArchiveWriter.h"

#include <QHash>
#include <QObject>
#include <QQmlEngine>
#include <QVariantMap>

namespace erabu {

class FileActions;

class Compressor : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QVariantList formats READ formats CONSTANT)

public:
    explicit Compressor(FileActions &actions, QObject *parent = nullptr);
    ~Compressor() override; // cancels what still runs
    static void setInstance(Compressor *c);
    static Compressor *create(QQmlEngine *, QJSEngine *);

    // [{ id, suffix, password, encryptNames, available }]; 7z is unavailable without 7zz
    QVariantList formats() const;
    Q_INVOKABLE QString suggestedName(const QStringList &paths) const;
    Q_INVOKABLE bool exists(const QString &folder, const QString &fileName) const;
    Q_INVOKABLE QString freeName(const QString &folder, const QString &fileName) const;
    // the dialog's answer: { paths, folder, name (with or without the suffix), format, password, encryptNames,
    // remember, overwrite }; false when it cannot start (the reason comes as message())
    Q_INVOKABLE bool compress(const QVariantMap &request);

    // start one job; returns the FileActions task id (0 when refused)
    quint64 start(archive::CompressOptions opt, bool rememberPassword = false);
    int running() const { return int(m_jobs.size()); }

signals:
    // 压缩到…: the view opens CompressDialog with these
    void dialogRequested(const QStringList &paths, const QString &folder, const QString &name);
    void message(const QString &text, const QString &kind);
    // a job ended (tests; the panel shows it)
    void finished(quint64 task, const erabu::archive::Result &result);

private:
    FileActions &m_actions;
    QHash<quint64, archive::CompressJob *> m_jobs;
};

} // namespace erabu
