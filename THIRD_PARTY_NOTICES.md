# Third-party notices

## Limusic and Orchard

Limusic is a Windows adaptation of [Orchard](https://github.com/SFG5453/Orchard)
by SFG545, Julian-FF2000 and the Orchard contributors. The application and
installer source are available under [GNU AGPL version 3 or later](LICENSE).
Third-party components retain their respective licenses. For each Windows
release, see the repository tag matching the release for the application
source, build scripts and pinned submodules.

## Qt and Windows

The Windows player dynamically loads Qt 6.12.0, copyright The Qt Company Ltd.
and other contributors, under the GNU Lesser General Public License version 3.
The Qt libraries, QML modules and plugins can be replaced with compatible
builds. You may modify the libraries and reverse engineer the application to
debug those modifications. Close the player and replace the matching DLLs
and modules in the installed version folder or the extracted portable ZIP.

- [Qt 6.12.0 source archive](https://download.qt.io/archive/qt/6.12/6.12.0/single/qt-everywhere-src-6.12.0.tar.xz)
  and [individual source modules](https://download.qt.io/archive/qt/6.12/6.12.0/submodules/).
- The Windows package includes `licenses/LGPL-3.0.txt` and `licenses/GPL-3.0.txt`.
  The [Qt third-party notices](licenses/qt-6.12.0) cover components identified
  in the Qt 6.12.0 MSVC kit and its source attribution files. The kit's SPDX
  inventories also describe development files outside the runtime package.
- Portions of this software are copyright © the FreeType Project
  (https://www.freetype.org/). All rights reserved.
  This software is based in part on the work of the Independent JPEG Group.

Windows supplies ICU and Direct3D. The player uses the Microsoft Visual C++
redistributable runtime. The Windows installer uses the installed .NET Framework 4.8.
The Microsoft components remain subject to their applicable Microsoft terms.

## Fonts and visuals

Limusic uses [Space Grotesk](https://github.com/floriankarsten/space-grotesk)
on desktop and in the Windows installer. Space Grotesk and Inter are distributed
under the SIL Open Font License 1.1. Their [font notices](app/qml/assets/fonts)
ship with the player. The installer embeds the Space Grotesk notice.

The application incorporates [Kawarp](third_party/kawarp/LICENSE) by Better
Lyrics and [Liquid Glass](third_party/liquidglass/LICENSE) by ybouane under
the MIT license. Their notices are embedded in the application.

## Optional Discord integration

The standard Windows distribution omits the Discord Social SDK. A developer
building the optional integration must obtain the SDK from Discord under the
[Discord Social SDK Terms](https://support-dev.discord.com/hc/en-us/articles/30225844245271-Discord-Social-SDK-Terms).
Integrated builds include the SDK's open source dependency notices in
`DiscordSocialSdk-Notices.txt`.

## Native libraries

The player embeds the notices for [QuickJS-NG](third_party/quickjs/LICENSE)
under the MIT license and [QtKeychain](third_party/qtkeychain/COPYING) under
the BSD 3-Clause license. The Windows package also includes the generated
YouTube provider dependency notices in `licenses/youtube-po-minter-licenses.txt`.
The Windows Rust dependency inventory and license texts are in
`licenses/Rust-Dependencies.txt`. This includes the Signalsmith Stretch
Rust bindings, Signalsmith Stretch and Signalsmith Linear under the MIT license.

## LiteRT

Limusic runs on-device lyric translation with Google LiteRT 2.2.0. The C API
headers from `litert_cc_sdk.zip` and the prebuilt runtimes from
`storage.googleapis.com/litert/binaries/2.2.0` are under `vendor/litert`.
LiteRT is licensed under the Apache License 2.0, preserved in
[`vendor/litert/LICENSE`](vendor/litert/LICENSE) and shipped with packages.

## Chromium CDM interface

`orchard-widevine-host` uses Chromium's Content Decryption Module interface
headers from `chromium.googlesource.com/chromium/cdm` at commit
`d6c4e1ea4c8fc3dcd98ac3ab5a981f63067223a4`, vendored under
`third_party/chromium_cdm`. They are licensed under the BSD 3-Clause license,
preserved in [`third_party/chromium_cdm/LICENSE`](third_party/chromium_cdm/LICENSE)
and shipped as `ChromiumCdm-LICENSE.txt`. The host uses the Widevine CDM
from an installed browser. The browser CDM is excluded from the package.

## AMD FidelityFX Super Resolution 1

The music video player upscales and sharpens small videos with FSR 1 from
`github.com/GPUOpen-Effects/FidelityFX-FSR` v1.0.2, a submodule at
`third_party/FidelityFX-FSR`. Orchard's shaders include `ffx_a.h` and
`ffx_fsr1.h` unchanged. They are licensed under the MIT license, preserved in
[`third_party/FidelityFX-FSR/license.txt`](third_party/FidelityFX-FSR/license.txt)
and shipped with packages.

## Microsoft Edge WebView2 SDK

The Windows sign-in helper uses the WebView2 SDK 1.0.4258.31 headers and loader
(`WebView2Loader.dll`), vendored under `vendor/webview2`. They are licensed under
the BSD 3-Clause license, preserved in
[`vendor/webview2/LICENSE.txt`](vendor/webview2/LICENSE.txt) and shipped with
Windows packages.

## Lyric translation models

Translation models are not bundled; Orchard downloads one language pack the
first time a song in that language is translated, and checks each file against
a pinned SHA-256.

- Standard Korean, Chinese, Russian, Arabic, Greek, Turkish, French, German,
  Spanish, Italian, Dutch and Catalan packs are the OPUS-MT tiny models by
  Helsinki-NLP (`Helsinki-NLP/opus-mt_tiny_<lang>-eng`), Apache License 2.0,
  fetched unchanged from Hugging Face at pinned commits.
- The standard Japanese pack is
  [`Mitsua/elan-mt-tiny-ja-en`](https://huggingface.co/Mitsua/elan-mt-tiny-ja-en)
  by the ELAN MITSUA Project / Abstract Engine, CC BY-SA 4.0. The converted
  model is distributed under the same license.
- High packs are the OPUS-MT base models by Helsinki-NLP
  (`Helsinki-NLP/opus-mt-<lang>-en`, and `opus-mt-grk-en` for Greek). The
  Chinese and Russian models are CC BY 4.0; the rest are Apache License 2.0.

Orchard converts the Japanese and High packs to int8 LiteRT with
[`scripts/translation`](scripts/translation) and hosts them at
[`SFG545/orchard-lyric-translation`](https://huggingface.co/SFG545/orchard-lyric-translation).

## Lucide Icons

Orchard vendors selected icons from Lucide Static 1.44.0 under
`app/qml/assets/lucide`. The icon source files retain their license marker, and
the complete applicable license text is bundled at
`app/qml/assets/lucide/LICENSE.txt`.

Lucide is licensed under the ISC License. Some Lucide icons are derived from
Feather Icons and are licensed under the MIT License. Copyright and permission
notices for both projects are preserved in the bundled license file.

## YouTube lyrics XML parsing

The YouTube provider bundles fast-xml-parser and its dependencies under the MIT
license. Their notices are preserved in
[`XML_PARSER_LICENSES.txt`](providers/youtube/XML_PARSER_LICENSES.txt).

## Native YouTube player extraction

The player matchers, built-in names, and initializer policy are based on
YouTube.js 18.0.0 by LuanRT. Its MIT license is preserved in
[`YOUTUBEJS_LICENSE`](core/native/youtube_extractor/YOUTUBEJS_LICENSE).

## AI-generated music detector

The C++ slop detector loads the logistic-regression weights from
[`lofcz/ai-music-detector`](https://huggingface.co/lofcz/ai-music-detector)
(`model.safetensors`, SHA-256
`9a8324d986bf5b2b6c62892c9bf61409ea476602339f29b1f02a3f3dd4939acd`), stored as
raw little-endian floats in
[`models/slop/fakeprint_lr.f32`](models/slop/fakeprint_lr.f32).
The model and its feature extraction are by Matěj Štágl under the MIT License,
preserved in [`slop_model/LICENSE`](app/src/playback/slop_model/LICENSE). The
method follows Afchar et al., "A Fourier Explanation of AI-music Artifacts"
(ISMIR 2025).

## Optional on-device DJ stems

The optional [stem setup](experiments/mix/STEMS.md) installs Open-Unmix for
PyTorch and UMX-HQ model weights separately on the user's device. The
[Open-Unmix project](https://github.com/sigsep/open-unmix-pytorch) is copyright
2019 Inria (Fabian-Robert Stöter, Antoine Liutkus), MIT license. See the
[UMX-HQ model record](https://zenodo.org/records/3370489) for model licensing.
The Windows installer and portable ZIP exclude these model weights and Python runtime.

## FFmpeg

The Windows package includes separate FFmpeg builds for media playback and
command-line processing.

- Qt Multimedia loads FFmpeg 9.0.1 shared libraries under LGPL version 2.1 or
  later. See the [FFmpeg 9.0.1 source archive](https://ffmpeg.org/releases/ffmpeg-9.0.1.tar.xz)
  and [Qt build scripts](https://code.qt.io/cgit/qt/qt5.git/tree/coin/provisioning?h=v6.12.0).
  The Windows package includes `licenses/LGPL-2.1.txt` and the additional
  [Qt Multimedia notices](licenses/qt-6.12.0/qtmultimedia.txt).
- The Windows setup script selects [Gyan Doshi's FFmpeg 9.1 Essentials](https://www.gyan.dev/ffmpeg/builds/)
  for `ffmpeg.exe` and `ffprobe.exe` under GPL version 3. See the
  [FFmpeg 9.1 source archive](https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz)
  and [build source revision](https://github.com/FFmpeg/FFmpeg/commit/74e4393595).
  `ffmpeg-LICENSE.txt` contains the GPL terms. `licenses/FFmpeg-Build.txt`
  lists the build configuration and external library versions.

When building the command-line tools from source without `LIMUSIC_FFMPEG_DIR`,
[scripts/build-ffmpeg-windows.sh](scripts/build-ffmpeg-windows.sh) builds
[FFmpeg n9.0.2](https://github.com/FFmpeg/FFmpeg/tree/n9.0.2) and
[libwebp v1.6.0](https://github.com/webmproject/libwebp/tree/v1.6.0).
This alternative uses LGPL version 2.1 or later and the libwebp BSD license.
Both license texts ship in `ffmpeg-LICENSE.txt` for that configuration.

## Orchard Connect libraries

Orchard Connect (`core/native/connect`), shared by the desktop app and the
Android app, links these libraries statically. Each is a git submodule under
`third_party`, and the desktop app bundles each license text under
`:/licenses`.

- [libdatachannel](https://github.com/paullouisageneau/libdatachannel) 0.24.6
  by Paul-Louis Ageneau: WebSocket and WebRTC data channel transports. Mozilla
  Public License 2.0, preserved in
  [`LICENSE`](third_party/libdatachannel/LICENSE). Its unmodified source is in
  that submodule.
- [libjuice](https://github.com/paullouisageneau/libjuice), bundled by
  libdatachannel: ICE. Mozilla Public License 2.0, preserved in
  [`LICENSE`](third_party/libdatachannel/deps/libjuice/LICENSE).
- [usrsctp](https://github.com/sctplab/usrsctp), bundled by libdatachannel: SCTP
  for data channels. BSD 3-Clause, preserved in
  [`LICENSE.md`](third_party/libdatachannel/deps/usrsctp/LICENSE.md).
- [plog](https://github.com/SergiusTheBest/plog), bundled by libdatachannel:
  logging. MIT, preserved in [`LICENSE`](third_party/libdatachannel/deps/plog/LICENSE).
- [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) 3.6.7: DTLS, HKDF, HMAC,
  ChaCha20-Poly1305 and random numbers. Dual-licensed Apache-2.0 OR
  GPL-2.0-or-later; Orchard uses it under Apache-2.0, preserved in
  [`LICENSE`](third_party/mbedtls/LICENSE).
- [JSON for Modern C++](https://github.com/nlohmann/json) 3.12.0 by Niels
  Lohmann: JSON. MIT, preserved in [`LICENSE.MIT`](third_party/json/LICENSE.MIT).
