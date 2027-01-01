// The other pane's folder in a split window, for the rows that put what they make there (Arke #1501: 解压到另一个窗格,
// 压缩到另一个窗格; menu/archive.rs peer_on_disk). The window sets the lookup; without one there is no other pane.
#pragma once

#include <QString>

#include <functional>

namespace erabu {

// the other pane's folder for the pane that shows `folder` ("" without a split)
void setPeerFolderLookup(std::function<QString(const QString &folder)> lookup);
// that folder when it is one on the disk (not in an archive, not recent:/), else ""
QString peerFolderOf(const QString &folder);

} // namespace erabu
