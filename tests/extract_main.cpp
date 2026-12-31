// erabu-extract: `hx-erabu extract` without the UI, for tests and headless machines (same code: ExtractCli.cpp)
#include "ExtractCli.h"

#include <QCoreApplication>

int main(int argc, char *argv[])
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("hx-erabu"));
    QStringList args = app.arguments().mid(1);
    if (args.value(0) == QLatin1String("extract"))
        args.removeFirst();
    return erabu::runExtractCli(args);
}
