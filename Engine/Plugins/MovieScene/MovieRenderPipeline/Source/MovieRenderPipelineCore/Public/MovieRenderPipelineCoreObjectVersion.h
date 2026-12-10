// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Misc/Guid.h"

#define UE_API MOVIERENDERPIPELINECORE_API

/** Custom serialization version for changes made to Movie Render Pipeline Core objects. */
struct FMovieRenderPipelineCoreObjectVersion
{
	enum Type : int32
	{
		PreVersioning = 0,

		/** Added bOnlyMatchComponents to some conditions within graph collections, defaulting to true. */
		OnlyMatchComponentsAdded,

		/** Added EMoviePipelineConfigMode to UMoviePipelineExecutorJob. Pre-existing assets derive the mode from pointer state in Serialize(). */
		JobConfigModeAdded,

		/** Added bHasInitializedLegacyPresetDefaults to UMoviePipelineExecutorJob. Pre-existing assets backfill the flag to "true". */
		JobInitializedLegacyDefaultsTrackingAdded,

		/** Added separate custom start/end frame overrides to Quick Render mode settings. */
		QuickRenderCustomFrameRangeOverridesAdded,

		/** Changed the Set Console Variable graph node from one CVar to an array of CVars. */
		SetCVarNodeUsesArray,

		/** Replaced expanded CVar property-bag names with compact, node-local identifiers. */
		SetCVarNodeUsesCompactPropertyIds,

		// --- Add new versions above this line ---
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	static UE_API const FGuid GUID;

	FMovieRenderPipelineCoreObjectVersion() = delete;
};

#undef UE_API
