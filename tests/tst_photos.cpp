// Photo names, and finding the last one.
#include "core/photos.h"

#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <QThread>

using namespace omacam;

class PhotosTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void names()
    {
        QTemporaryDir dir;
        const QDateTime when(QDate(2026, 12, 7), QTime(9, 5, 3));
        const QString first = stillPath(dir.path(), when);
        QCOMPARE(first, dir.filePath("Photo 2026-12-07 09.05.03.jpg"));
        QVERIFY(QFile(first).open(QIODevice::WriteOnly));
        const QString second = stillPath(dir.path(), when);
        QCOMPARE(second, dir.filePath("Photo 2026-12-07 09.05.03 2.jpg"));
        QVERIFY(QFile(second).open(QIODevice::WriteOnly));
        QCOMPARE(stillPath(dir.path(), when), dir.filePath("Photo 2026-12-07 09.05.03 3.jpg"));
    }

    void latest()
    {
        QTemporaryDir dir;
        QCOMPARE(latestPhoto(dir.path()), QString());
        auto touch = [&](const QString &name, int secondsAgo) {
            QFile f(dir.filePath(name));
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("x");
            f.flush();
            f.setFileTime(QDateTime::currentDateTime().addSecs(-secondsAgo), QFileDevice::FileModificationTime);
        };
        touch("Photo 2026-12-01 10.00.00.jpg", 300);
        touch("Photo 2026-12-02 10.00.00.jpg", 100);
        touch("Screenshot.png", 1);
        touch("holiday.jpg", 1);
        QCOMPARE(latestPhoto(dir.path()), dir.filePath("Photo 2026-12-02 10.00.00.jpg"));
    }
};

QTEST_GUILESS_MAIN(PhotosTest)
#include "tst_photos.moc"
