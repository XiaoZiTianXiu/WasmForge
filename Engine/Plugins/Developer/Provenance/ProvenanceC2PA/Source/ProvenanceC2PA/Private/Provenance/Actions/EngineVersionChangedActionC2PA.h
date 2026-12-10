// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "C2pa/C2paFFI.h"
#include "Misc/Optional.h"
#include "Provenance/Data/History/EngineIdentity.h"

class FJsonObject;
struct FEngineIdentitySettings;

/**
 * Records that the engine recording into a manifest changed partway through.
 *
 * A custom action because the specification has none that fits. The nearest, c2pa.version_updated, is deprecated by
 * 18.15.11 and meant a new version of the asset rather than of the software that made it.
 *
 * An action rather than a second assertion because it is something that happened at a point in the run of actions,
 * where the assertion states who is recording now. The two together are what let an action be attributed to a build.
 */
namespace UE::ProvenanceC2PA::EngineVersionChangedAction
{
/**
 * Records the change into the manifest InBuilder is building.
 *
 * @param InPreviousEngine The build that was recording before this point, not the one recording now.
 * @return Whether the action was recorded. The reason for a failure is already logged.
 */
bool AddEngineVersionChangedAction(
	C2paFFI::FC2paBuilder& InBuilder, const FEngineIdentity& InPreviousEngine, const FEngineIdentitySettings& InEngineIdentitySettings
	);

/**
 * @return The build InAction says was recording before it, or unset where InAction is not one of these or carries no
 * readable payload.
 */
TOptional<FEngineIdentity> ReadPreviousEngine(const FJsonObject& InAction);
}

#endif // WITH_C2PA
