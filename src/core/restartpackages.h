// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

#include "updatebackend.h"

#include <QStringList>

/**
 * Judges a batch of updates by the restart flags of the advisories, and by lists
 * of packages for updates that have no flag or no advisory.
 */
namespace RestartPackages
{
/// Where DNF5 looks for packages that administrators want to restart for, most important first.
QStringList dropInDirectories();

/// For the Smart mode: the reason to wait for a restart, which is the first such
/// package, or one that this program cannot judge. Empty if the batch can be
/// installed into the running system.
QString firstMatch(const QList<PendingUpdate> &updates, const QStringList &extraPatterns, const QStringList &directories = dropInDirectories());

/// What the user should restart once the batch was installed into the running system.
PendingUpdate::Restart neededAfter(const QList<PendingUpdate> &updates, const QStringList &extraPatterns, const QStringList &directories = dropInDirectories());
}
