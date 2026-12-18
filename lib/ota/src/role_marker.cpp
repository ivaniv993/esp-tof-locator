#include "ota_logic.h"

// The role marker of this firmware. A board in update mode installs an
// uploaded image only if it finds the marker of its own role in it
// (ota::RoleCheck), so the full marker of a role must exist only in the
// firmware of that role: it is spelled out here, once per build, and nowhere
// else (MarkerMatcher assembles its search pattern at run time).
// FW_ROLE_BEACON / FW_ROLE_TAG come from platformio.ini.
//
// The marker stays in the image only because the update mode reads it
// through imageRole(): the linker drops unreferenced data (--gc-sections),
// whatever attributes it has. scripts/build_site.py fails the build if a
// published firmware.bin lacks its marker.

#if defined(FW_ROLE_BEACON)
extern "C" const char kTofRoleMarker[] = "TOF-ROLE=beacon";
#elif defined(FW_ROLE_TAG)
extern "C" const char kTofRoleMarker[] = "TOF-ROLE=tag";
#else
extern "C" const char kTofRoleMarker[] = "TOF-ROLE=none";  // host tests
#endif

namespace ota {

const char* imageRole() { return kTofRoleMarker + 9; }  // after "TOF-ROLE="

}  // namespace ota
