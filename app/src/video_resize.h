/*
 * Copyright (C) 2026 SFG545
 *
 * This file is part of Orchard.
 *
 * Orchard is free software: you can redistribute it and/or modify it under the
 * terms of the GNU Affero General Public License as published by the Free
 * Software Foundation, either version 3 of the License, or (at your option) any
 * later version.
 *
 * Orchard is distributed in the hope that it will be useful, but WITHOUT ANY
 * WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS FOR A
 * PARTICULAR PURPOSE. See the GNU Affero General Public License for more
 * details.
 *
 * You should have received a copy of the GNU Affero General Public License
 * along with Orchard. If not, see <https://www.gnu.org/licenses/>.
 */

#pragma once

#include "playback/music_video_controller.h"
#include <QQuickWindow>

// Limit the Qt-private D3D11 integration to the Windows build it was tested with.
#if defined(Q_OS_WIN) && QT_VERSION == QT_VERSION_CHECK(6, 12, 0) && __has_include(<QtGui/private/qrhid3d11_p.h>)
#include <QElapsedTimer>
#include <QtGui/private/qrhid3d11_p.h>
#include <atomic>
#include <memory>

namespace Limusic {

inline void installVideoResizePacing(QQuickWindow *window, MusicVideoController *video) {
  if (qstrcmp(qVersion(), QT_VERSION_STR) != 0 ||
      window->rendererInterface()->graphicsApi() != QSGRendererInterface::Direct3D11 ||
      qEnvironmentVariableIsSet("LIMUSIC_DISABLE_VIDEO_RESIZE_PACING"))
    return;

  struct State {
    std::atomic_bool active{false};
    // Only the render thread touches the remaining fields.
    QSize size;
    QElapsedTimer resized;
    UINT savedInterval = 0;
  };
  auto state = std::make_shared<State>();
  const auto update = [video, state] {
    state->active = video->isOpen() && video->status() == QStringLiteral("ready");
  };
  update();
  QObject::connect(video, &MusicVideoController::changed, window, update);

  // During a drag, waiting for the next refresh on every intermediate size
  // holds up the next window update. Keep the swap chain and its flags intact.
  QObject::connect(window, &QQuickWindow::beforeRendering, window, [window, state] {
    if (!state->active || !window->swapChain()) {
      state->size = {};
      state->resized.invalidate();
      return;
    }
    auto *chain = static_cast<QD3D11SwapChain *>(window->swapChain());
    const QSize size = chain->currentPixelSize();
    if (state->size != size) {
      if (!state->size.isEmpty())
        state->resized.start();
      state->size = size;
    }
    if (state->resized.isValid() && state->resized.elapsed() < 75 && chain->swapInterval) {
      state->savedInterval = chain->swapInterval;
      chain->swapInterval = 0;
    }
  }, Qt::DirectConnection);
  QObject::connect(window, &QQuickWindow::afterFrameEnd, window, [window, state] {
    if (state->savedInterval && window->swapChain())
      static_cast<QD3D11SwapChain *>(window->swapChain())->swapInterval = state->savedInterval;
    state->savedInterval = 0;
  }, Qt::DirectConnection);
}

} // namespace Limusic
#else
namespace Limusic {
inline void installVideoResizePacing(QQuickWindow *, MusicVideoController *) {}
}
#endif
