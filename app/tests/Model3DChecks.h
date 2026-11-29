#pragma once

// The Camera family's (m3) checks: Camera Phase 3, round 3A - the 3D drawing engine (src/scene3d/), with no
// UI yet. See Model3DChecks.cpp. `check` is the family's own (CameraTest.cpp): the label, whether it holds,
// what was measured.

#include <QString>

#include <functional>

using Model3DCheck = std::function<void(const QString &label, bool ok, const QString &detail)>;

void runModel3DChecks(const QString &scratch, const Model3DCheck &check);
