// hx-pick: kdialog's file options (--getopenfilename, --getsavefilename, --getexistingdirectory, --multiple,
// --separate-output, --title) answered by the resident hx-erabu service over D-Bus
#pragma once

#include "FileFilter.h"

#include <QList>
#include <QStringList>

namespace erabu {

// kdialog filter text: "*.png *.jpg|Images\n*|All", "Images (*.png *.jpg)" or MIME types "image/png text/plain"
QList<FileFilter> parseKdialogFilter(const QString &text);
int runPickCli(const QStringList &args);

} // namespace erabu
