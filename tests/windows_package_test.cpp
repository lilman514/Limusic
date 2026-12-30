// SPDX-License-Identifier: AGPL-3.0-or-later
#include "update/windows_package.h"

#include <QtCore/private/qzipwriter_p.h>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>
#include <qt_windows.h>

using namespace Limusic::Packages;

namespace {
bool writeFile(const QString &path, const QByteArray &data)
{
    QFile file(path);
    return QDir().mkpath(QFileInfo(path).absolutePath())
        && file.open(QIODevice::WriteOnly | QIODevice::NewOnly)
        && file.write(data) == data.size() && file.flush();
}

bool fixture(const QString &file, const QString &extra = {}, bool symlink = false)
{
    QZipWriter writer(file);
    writer.setCompressionPolicy(QZipWriter::NeverCompress);
    for (const char *name : {"Limusic.exe", "Qt6Core.dll", "limusic-mix-preview.exe", "platforms/qwindows.dll"})
        writer.addFile(name, QByteArrayLiteral("test fixture"));
    if (symlink)
        writer.addSymLink(extra, "Limusic.exe");
    else if (!extra.isEmpty())
        writer.addFile(extra, QByteArrayLiteral("test fixture"));
    writer.close();
    return writer.status() == QZipWriter::NoError;
}

bool clean(const QString &root)
{
    return QDir(QDir(root).filePath("versions")).entryList({".staging-*"}, QDir::Dirs | QDir::Hidden).isEmpty();
}
} // namespace

class WindowsPackageTest : public QObject {
    Q_OBJECT
private slots:
    void tags()
    {
        QCOMPARE(parseTag("limusic-v1.10.0"), QVersionNumber(1, 10, 0));
        QVERIFY(parseTag("limusic-v1.10.0") > parseTag("limusic-v1.9.99"));
        for (const char *bad : {"", "1.2.3", "v1.2.3", "Limusic-v1.2.3", "limusic-v01.2.3",
                                "limusic-v1.2.3\n", "limusic-v1.2", "limusic-v1.2.3.0", "limusic-v1.2.3-beta",
                                "limusic-v1.2.3.incomplete", "limusic-v65536.0.1", "limusic-v1.-2.3",
                                "limusic-v../1.2.3", "limusic-v1.2.3/other"})
            QVERIFY2(parseTag(bad).isNull(), bad);
        QVERIFY(directory("relative", QVersionNumber(1, 2, 3)).isEmpty());
        QVERIFY(directory(root(), QVersionNumber(1, 2)).isEmpty());
    }

    void incompleteOrUnversioned()
    {
        QTemporaryDir home;
        QVERIFY(home.isValid());
        const auto folder = directory(home.path(), QVersionNumber(2, 3, 4));
        QCOMPARE(folder, home.filePath("versions/limusic-v2.3.4"));
        for (const char *name : {"Limusic.exe", "Qt6Core.dll", "platforms/qwindows.dll"})
            QVERIFY(writeFile(QDir(folder).filePath(name), "inert"));
        QVERIFY(!packaged(folder));
        QVERIFY(writeFile(QDir(folder).filePath("limusic-mix-preview.exe"), "inert"));
        QVERIFY(packaged(folder));
        QVERIFY(latest(home.path()).isNull());
        const auto zip = home.filePath("test.zip");
        QVERIFY(fixture(zip));
        QVERIFY(!install(home.path(), QVersionNumber(2, 3, 4), zip, {}).isEmpty());
        QVERIFY(packaged(folder));
        QVERIFY(clean(home.path()));
    }

    void cancelledOrBusy()
    {
        QTemporaryDir home;
        QVERIFY(home.isValid());
        const QVersionNumber version(1, 0, 3);
        const auto zip = home.filePath("test.zip");
        QVERIFY(fixture(zip));
        const auto stop = std::make_shared<std::atomic_bool>(true);
        QVERIFY(!install(home.path(), version, zip, stop).isEmpty());
        QVERIFY(!QFileInfo::exists(home.filePath("versions")));
        const auto file = QDir::toNativeSeparators(home.filePath("update.lock")).toStdWString();
        HANDLE lock = CreateFileW(file.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
                                  OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        QVERIFY(lock != INVALID_HANDLE_VALUE);
        stop->store(false);
        const auto busy = install(home.path(), version, zip, stop);
        CloseHandle(lock);
        QVERIFY(busy.contains("lock"));
        QVERIFY(clean(home.path()));
    }

    void unsafeArchives()
    {
        QTemporaryDir home;
        QVERIFY(home.isValid());
        const QVersionNumber v(1, 0, 3);
        int index = 0;
        for (const char *entry : {"../escape", "folder/../../escape", "a\\..\\escape", "/absolute",
                                  "C:/absolute", "music:stream", "CON.exe", "dir/NUL.txt", "file.",
                                  "file ", "liMusic.exe", "folder//other", "a/./b", "link"}) {
            const QString name = QString::fromUtf8(entry);
            const QString zip = home.filePath(QString::number(++index) + ".zip");
            QVERIFY(fixture(zip, name, name == "link"));
            QVERIFY2(!install(home.path(), v, zip, {}).isEmpty(), entry);
            QVERIFY(!QFileInfo::exists(home.filePath("versions/escape")));
            QVERIFY(!QFileInfo::exists(directory(home.path(), v)));
            QVERIFY(clean(home.path()));
        }
    }

    void releaseArchive()
    {
        const QString zip = qEnvironmentVariable("LIMUSIC_TEST_ZIP");
        if (zip.isEmpty()) QSKIP("Set LIMUSIC_TEST_ZIP and LIMUSIC_TEST_VERSION for a release check.");
        const QString value = qEnvironmentVariable("LIMUSIC_TEST_VERSION");
        const auto v = parseTag(value.startsWith("limusic-v") ? value : "limusic-v" + value);
        QVERIFY(!v.isNull());
        QTemporaryDir home;
        QVERIFY(home.isValid());
        const auto target = directory(home.path(), v);
        QVERIFY(writeFile(QDir(target).filePath("keep.txt"), "incomplete installation"));
        const QString error = install(home.path(), v, zip, std::make_shared<std::atomic_bool>(false));
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QCOMPARE(latest(home.path()), v);
        QVERIFY(packaged(target));
        const QDir versions(home.filePath("versions"));
        const auto backups = versions.entryList({"*.incomplete-*"}, QDir::Dirs);
        QCOMPARE(backups.size(), 1);
        QVERIFY(QFileInfo::exists(versions.filePath(backups.first() + "/keep.txt")));
        QVERIFY(install(home.path(), v, "missing.zip", {}).isEmpty());
        QVERIFY(install(home.path(), QVersionNumber(0, 0, 0), "missing.zip", {}).isEmpty());

        const QVersionNumber wrong(v.majorVersion(), v.minorVersion(), (v.microVersion() + 1) % 65536);
        const auto renamed = directory(home.path(), wrong);
        QVERIFY(QDir().rename(target, renamed));
        QVERIFY(packaged(renamed));
        QVERIFY(latest(home.path()).isNull());
        QVERIFY(QDir().rename(renamed, target));
        QCOMPARE(latest(home.path()), v);
        QVERIFY(clean(home.path()));
    }
};

QTEST_GUILESS_MAIN(WindowsPackageTest)
#include "windows_package_test.moc"
