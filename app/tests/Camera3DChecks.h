#pragma once

// The Camera family's (c4a) checks and (c4m) measurements: Camera Phase 4, round 4A - the 3D shot camera's engine
// (src/camera/Camera3D, src/camera/Shot3D, the set's pictures in src/scene3d/ModelRenderer), with no UI yet. See
// Camera3DChecks.cpp. `check` is the family's own (CameraTest.cpp): the label, whether it holds, what was measured;
// `say` writes a line of the report that is not a check (what was measured, never judged).

#include <QString>

#include <functional>

using Camera3DCheck = std::function<void(const QString &label, bool ok, const QString &detail)>;
using Camera3DSay = std::function<void(const QString &line)>;

void runCamera3DChecks(const QString &scratch, const Camera3DCheck &check, const Camera3DSay &say);
// THE MEASUREMENTS (SANKO_CAMERA_ONLY=c4m; the user's (g) and (e)): playback, scrubbing, MP4 export and memory for a
// switched scene with cards only, with a 3D room, and Depth-Tested with the plain and the smooth edge; and decision
// 7's off-centre stretch on a real model. A table, reported and never judged.
void runCamera3DMeasurements(const QString &scratch, const Camera3DSay &say);
