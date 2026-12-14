#pragma once

// Workaround for a lost window-size update in Qt's Android plugin.
//
// Qt learns the on-screen size of the app from QtRootLayout.onSizeChanged(),
// which forwards to the native handleLayoutSizeChanged(). That call only reaches
// the platform screen once the screen object exists; before that it is cached in
// a slot that accepts only the very first value (androidjnimain.cpp's
// `else if (defaultAvailableGeometry().isNull())`). So a rotation that lands
// while the app is still starting up is dropped permanently: the QWindow, and
// every `Screen.*` binding in QML, stay laid out for the launch orientation.
//
// This re-asserts the activity's current layout size, which is always the real
// one, so the screen, the window and the QML bindings catch up. Safe to call any
// number of times: it does nothing while the two sizes agree. Implemented by
// androidwindow_android.cpp; androidwindow_stub.cpp is a no-op elsewhere.
void questerReconcileAndroidWindowSize();
