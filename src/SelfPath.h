#pragma once

#include <QString>

// The file that IS this program on disk: $APPIMAGE when run from an AppImage
// (applicationFilePath() would point into its temporary mount), else the
// running binary. `uykusuz install` copies this file.
namespace SelfPath {

QString get();
bool isAppImage();

}  // namespace SelfPath
