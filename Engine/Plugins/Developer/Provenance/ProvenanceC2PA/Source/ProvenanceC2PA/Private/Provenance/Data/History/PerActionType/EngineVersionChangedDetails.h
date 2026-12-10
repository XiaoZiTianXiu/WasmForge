// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "Provenance/Data/History/EngineIdentity.h"
#include "UObject/ObjectMacros.h"

#include "EngineVersionChangedDetails.generated.h"

/**
 * Which build was recording before this point, recorded where the answer changed.
 *
 * The build recording is stated once, by the com.epicgames.unreal.engine assertion. These mark the places in the
 * run of actions where it used to be something else, so an action can be attributed to the build that wrote it: it was
 * the one named by the nearest of these after it, or the assertion's where there is none.
 *
 * At global scope with the plugin's name on it because UHT has no support for a reflected type inside a namespace. Use
 * the alias below, not this name.
 */
USTRUCT()
struct FProvenanceC2PA_EngineVersionChangedDetails
{
	GENERATED_BODY()

	UPROPERTY()
	FProvenanceC2PA_EngineIdentity PreviousEngine;
};

namespace UE::ProvenanceC2PA
{
using FEngineVersionChangedDetails = FProvenanceC2PA_EngineVersionChangedDetails;
}
