// erabu-compress: `hx-erabu compress` without the UI, for tests and headless machines (same code: CompressCli.cpp)
#include "CompressCli.h"

#include <QCoreApplication>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("hx-erabu"));
    QStringList args = app.arguments().mid(1);
    if (args.value(0) == QLatin1String("compress"))
        args.removeFirst();
    return erabu::runCompressCli(args);
}
