// Non-Android platforms: no foreground service needed for background
// playback. Compiled only when ANDROID is not set (see CMakeLists.txt).

#if !defined(Q_OS_ANDROID)

#include "mediaservice.h"

void questerMediaServiceUpdate(bool, const QString &, const QString &)
{
}

void questerMediaServiceStop()
{
}

void questerMediaServiceSetTarget(QObject *)
{
}

#endif // !Q_OS_ANDROID
