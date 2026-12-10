// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Provenance/Data/History/ManifestHistory.h"

/**
 * Notices that an asset's recorded work was done by a build that is no longer the one running.
 *
 * A manifest states one engine build, so a history written across an upgrade would otherwise name only the last one and
 * silently attribute everything earlier to it. Recording the change keeps the earlier build in the manifest, in the
 * place among the actions where it stopped being the answer.
 */
namespace UE::ProvenanceC2PA::EngineIdentityUpdate
{
/**
 * Brings what InOutHistory says about the engine up to the build that is running, recording the change as an action.
 *
 * Does nothing where no build has recorded itself yet: an asset that has recorded nothing has no earlier version to
 * have changed from. Call before anything else can append, so the change is recorded ahead of the work that follows it.
 *
 * Which build is running is EngineVersionUtils::GetEngineVersion's answer rather than FEngineVersion::Current's, which
 * is what lets a test make one build look like two.
 */
void ReconcileWithRunningEngine(FManifestHistory& InOutHistory);
}
