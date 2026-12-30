// SPDX-License-Identifier: AGPL-3.0-or-later
#pragma once
#include "limusic_identity.h"
#include "windows_package.h"

#include <QDir>
#include <QFileInfo>
#include <QScopeGuard>
#include <qt_windows.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <propkey.h>
#include <wrl/client.h>

namespace Limusic::Shortcuts {
using Microsoft::WRL::ComPtr;
enum class Result { Unchanged, Updated, Ignored, Failed };

inline Result identify(const QString &file, const QString &root, const QString &icon = {}, bool *linked = nullptr) {
    const auto path = QDir::toNativeSeparators(file).toStdWString();
    WIN32_FILE_ATTRIBUTE_DATA attributes{};
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &attributes) ||
        (attributes.dwFileAttributes & (FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT)) ||
        attributes.nFileSizeHigh || attributes.nFileSizeLow > 1024 * 1024) return Result::Ignored;
    ComPtr<IShellLinkW> link;
    ComPtr<IPersistFile> disk;
    ComPtr<IPropertyStore> properties;
    if (FAILED(CoCreateInstance(__uuidof(ShellLink), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&link))) ||
        FAILED(link.As(&disk)) || FAILED(link.As(&properties)) ||
        FAILED(disk->Load(path.c_str(), STGM_READWRITE))) return Result::Failed;

    wchar_t target[4096]{}, args[4096]{};
    if (link->GetPath(target, 4096, nullptr, SLGP_RAWPATH) != S_OK ||
        FAILED(link->GetArguments(args, 4096)) || *args) return Result::Ignored;
    const auto to = QDir::fromNativeSeparators(QString::fromWCharArray(target));
    const auto version = Packages::parseTag(QFileInfo(to).dir().dirName());
    const auto expected = Packages::directory(root, version) + "/Limusic.exe";
    if (version.isNull() || expected.compare(to, Qt::CaseInsensitive) != 0) return Result::Ignored;

    PROPVARIANT stored{};
    if (FAILED(properties->GetValue(PKEY_AppUserModel_ID, &stored))) return Result::Failed;
    const auto clear = qScopeGuard([&] { PropVariantClear(&stored); });
    const bool named = stored.vt == VT_LPWSTR && stored.pwszVal && *stored.pwszVal;
    if ((named && wcscmp(stored.pwszVal, windowsId) != 0) ||
        (stored.vt != VT_EMPTY && stored.vt != VT_LPWSTR)) return Result::Ignored;

    bool changed = false;
    if (!named) {
        PROPVARIANT id{};
        id.vt = VT_LPWSTR;
        id.pwszVal = const_cast<wchar_t *>(windowsId);
        if (FAILED(properties->SetValue(PKEY_AppUserModel_ID, id))) return Result::Failed;
        changed = true;
    }
    if (!icon.isEmpty()) {
        wchar_t location[4096]{};
        int index = 0;
        if (SUCCEEDED(link->GetIconLocation(location, 4096, &index)) && !index) {
            const auto path = QDir::fromNativeSeparators(QString::fromWCharArray(location));
            bool active = !path.compare(icon, Qt::CaseInsensitive);
            if (!active && (path.isEmpty() || !path.compare(to, Qt::CaseInsensitive)) &&
                SUCCEEDED(link->SetIconLocation(QDir::toNativeSeparators(icon).toStdWString().c_str(), 0)))
                active = changed = true;
            if (linked) *linked = active;
        }
    }
    if (!changed) return Result::Unchanged;
    if (FAILED(disk->Save(nullptr, TRUE))) return Result::Failed;
    SHChangeNotify(SHCNE_UPDATEITEM, SHCNF_PATHW, path.c_str(), nullptr);
    return Result::Updated;
}

inline QStringList sync(const QString &root, const QString &icon = {}) {
    QStringList links;
    const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(init)) return {};
    const auto done = qScopeGuard([] { CoUninitialize(); });
    const auto update = [&](const KNOWNFOLDERID &key, const QString &suffix) {
        PWSTR folder = nullptr;
        if (SUCCEEDED(SHGetKnownFolderPath(key, KF_FLAG_DONT_VERIFY, nullptr, &folder))) {
            const auto file = QDir(QString::fromWCharArray(folder)).filePath(suffix);
            bool linked = false;
            if (identify(file, root, icon, &linked) != Result::Failed && linked) links.append(file);
        }
        CoTaskMemFree(folder);
    };
    update(FOLDERID_Programs, "Limusic.lnk");
    update(FOLDERID_UserPinned, "TaskBar/Limusic.lnk");
    return links;
}
} // namespace Limusic::Shortcuts
