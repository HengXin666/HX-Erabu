// Corpus replay without libFuzzer (any compiler): runs LLVMFuzzerTestOneInput over every file in the given files or
// directories, so the seeds and the regression inputs run as an ordinary ctest
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>

#include <cstdint>
#include <cstdio>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int main(int argc, char **argv)
{
    int n = 0;
    for (int i = 1; i < argc; ++i) {
        QStringList files;
        const QString arg = QFile::decodeName(argv[i]);
        if (QFileInfo(arg).isDir()) {
            QDirIterator it(arg, QDir::Files, QDirIterator::Subdirectories);
            while (it.hasNext())
                files.append(it.next());
            files.sort();
        } else {
            files.append(arg);
        }
        for (const QString &f : files) {
            QFile in(f);
            if (!in.open(QIODevice::ReadOnly))
                continue;
            const QByteArray b = in.readAll();
            QElapsedTimer t;
            t.start();
            LLVMFuzzerTestOneInput(reinterpret_cast<const uint8_t *>(b.constData()), size_t(b.size()));
            if (t.elapsed() > 20000)
                std::fprintf(stderr, "slow: %s %lld ms\n", qPrintable(f), qint64(t.elapsed()));
            ++n;
        }
    }
    std::printf("replayed %d inputs\n", n);
    return 0;
}
