// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "update/windows_artwork.h"
#include <QTemporaryDir>
#include <QTest>

namespace {

void checkShortcutGrouping()
{
    using namespace Limusic::Shortcuts;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
    const auto done = qScopeGuard([] { CoUninitialize(); });
    const auto player = QDir::toNativeSeparators(Limusic::Packages::directory(dir.path(), QVersionNumber(1, 9, 9)) + "/Limusic.exe");
    const auto create = [&](const QString &file, const QString &target, const wchar_t *args) {
        ComPtr<IShellLinkW> link;
        ComPtr<IPersistFile> disk;
        QVERIFY(SUCCEEDED(CoCreateInstance(__uuidof(ShellLink), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))));
        QVERIFY(SUCCEEDED(link.As(&disk)));
        QVERIFY(SUCCEEDED(link->SetPath(target.toStdWString().c_str())));
        QVERIFY(SUCCEEDED(link->SetArguments(args)));
        QVERIFY(SUCCEEDED(disk->Save(QDir::toNativeSeparators(file).toStdWString().c_str(), TRUE)));
    };
    const auto path = dir.filePath("Limusic.lnk");
    create(path, player, L"");
    QCOMPARE(identify(path, dir.path()), Result::Updated);
    QCOMPARE(identify(path, dir.path()), Result::Unchanged);
    const auto icon = dir.filePath("Limusic-live.ico");
    QCOMPARE(identify(path, dir.path(), icon), Result::Updated);
    QCOMPARE(identify(path, dir.path(), icon), Result::Unchanged);
    QCOMPARE(identify(path, dir.path(), dir.filePath("other.ico")), Result::Unchanged);
    create(path, player, L"--custom");
    QCOMPARE(identify(path, dir.path()), Result::Ignored);
    create(path, player, L"");
    QCOMPARE(identify(path, dir.path() + "/other"), Result::Ignored);
}

void checkTaskbarIdentity()
{
    using namespace Limusic::Shortcuts;
    const auto window = CreateWindowW(L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, nullptr, nullptr);
    QVERIFY(window);
    const auto close = qScopeGuard([&] { DestroyWindow(window); });
    WindowIdentity identity;
    QVERIFY(identity.attach(window, "C:/test/live.ico"));
    ComPtr<IPropertyStore> properties;
    QVERIFY(SUCCEEDED(SHGetPropertyStoreForWindow(window, IID_PPV_ARGS(&properties))));
    const auto value = [&](REFPROPERTYKEY key) {
        PROPVARIANT v{};
        const auto clear = qScopeGuard([&] { PropVariantClear(&v); });
        return SUCCEEDED(properties->GetValue(key, &v)) && v.vt == VT_LPWSTR
            ? QString::fromWCharArray(v.pwszVal) : QString();
    };
    QCOMPARE(value(PKEY_AppUserModel_ID), QString::fromWCharArray(Limusic::windowsId));
    QCOMPARE(value(PKEY_AppUserModel_RelaunchIconResource), QDir::toNativeSeparators("C:/test/live.ico,0"));
    for (const QString &file : {QStringLiteral("C:/test/live.ico.frame.ico"), QStringLiteral("C:/test/live.ico"),
                                QStringLiteral("C:/test/live.ico.frame.ico")}) {
        QVERIFY(identity.refresh(file));
        QCOMPARE(value(PKEY_AppUserModel_ID), QString::fromWCharArray(Limusic::windowsId));
        QCOMPARE(value(PKEY_AppUserModel_RelaunchIconResource), QDir::toNativeSeparators(file + ",0"));
    }
    identity.clear();
    QVERIFY(value(PKEY_AppUserModel_ID).isEmpty() && value(PKEY_AppUserModel_RelaunchIconResource).isEmpty());
}

void checkPinnedArtwork()
{
    using namespace Limusic::Shortcuts;
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const auto path = dir.filePath("test.ico");
    QImage original(48,48,QImage::Format_ARGB32);
    original.fill(Qt::green);
    QVERIFY(writeIcon(path, original));
    QWindow player;
    const auto alternate = path + ".frame.ico";
    auto change = [&](QColor color) {
        auto tile = original;
        tile.fill(color);
        tile.setPixelColor(36,36,QColor(16,35,34));
        player.setIcon(QIcon(QPixmap::fromImage(tile)));
    };
    change(Qt::green);
    {
        TaskbarArtwork artwork(&player, path, original);
        ComPtr<IPropertyStore> properties;
        if (QGuiApplication::platformName() == "windows")
            QVERIFY(SUCCEEDED(SHGetPropertyStoreForWindow(reinterpret_cast<HWND>(player.winId()),
                                                         IID_PPV_ARGS(&properties))));
        const auto groupMatches = [&](const QColor &expected) {
            if (!properties) return true;
            PROPVARIANT v{};
            const auto clear = qScopeGuard([&] { PropVariantClear(&v); });
            if (FAILED(properties->GetValue(PKEY_AppUserModel_RelaunchIconResource, &v)) ||
                v.vt != VT_LPWSTR) return false;
            const auto name = QDir::fromNativeSeparators(QString::fromWCharArray(v.pwszVal));
            if (name != path+",0" && name != alternate+",0") return false;
            const QImage current(name.chopped(2));
            return !current.isNull() && current.pixelColor(24,24) == expected;
        };
        change(Qt::blue);
        QTRY_COMPARE(QImage(path).pixelColor(24,24), QColor(Qt::blue));
        QTRY_COMPARE(QImage(alternate).pixelColor(24,24), QColor(Qt::blue));
        QTRY_VERIFY(groupMatches(Qt::blue));
        for (const auto color : {Qt::cyan, Qt::darkYellow, Qt::magenta, Qt::blue}) {
            change(color);
            QTRY_COMPARE(QImage(path).pixelColor(24,24), QColor(color));
            QTRY_COMPARE(QImage(alternate).pixelColor(24,24), QColor(color));
            QTRY_VERIFY(groupMatches(color));
        }
        change(Qt::yellow);
        change(Qt::red);
        QTRY_COMPARE(QImage(path).pixelColor(24,24), QColor(Qt::red));
        QTRY_VERIFY(groupMatches(Qt::red));
    }
    QCOMPARE(QImage(path).pixelColor(24,24), QColor(Qt::green));
    QCOMPARE(QImage(alternate).pixelColor(24,24), QColor(Qt::green));
}

void checkTaskbarReveal()
{
    using namespace Limusic::Shortcuts;
    constexpr RECT screen{0,0,1920,1080};
    QVERIFY(!onScreen({0,1078,1920,1126}, screen));
    QVERIFY(!onScreen({0,1058,1920,1106}, screen));
    QVERIFY(onScreen({0,1032,1920,1080}, screen));
    QVERIFY(!onScreen({0,-44,1920,2}, screen));
    QVERIFY(onScreen({0,0,1920,48}, screen));
    QVERIFY(!onScreen({-47,0,1,1080}, screen));
    QVERIFY(onScreen({-1280,0,-1232,1024}, {-1280,0,0,1024}));
    QVERIFY(onScreen({1872,0,1920,1080}, screen));

    RevealRetry retry;
    QVERIFY(!retry.ready(true));
    for (int n=0; n<3; ++n) {
        retry.arm();
        QVERIFY(!retry.ready(false));
        retry.arm();
        QVERIFY(!retry.ready(true));
        QVERIFY(!retry.ready(false));
        QVERIFY(!retry.ready(true));
        QVERIFY(retry.ready(true));
        QVERIFY(!retry.ready(true));
    }
}
} // namespace
