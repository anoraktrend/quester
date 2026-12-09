#pragma once

#include <QString>

class QObject;

// Drives the Android foreground media-playback service (notification +
// lock-screen controls) so playback continues while the app is in the
// background. No-op on desktop/macOS (implemented by mediaservice_stub.cpp).
void questerMediaServiceUpdate(bool playing, const QString &title, const QString &artist);
void questerMediaServiceStop();

// Registers the player object that receives media-button actions
// (NativeBridge.onMediaAction via JNI on Android).
void questerMediaServiceSetTarget(QObject *player);
