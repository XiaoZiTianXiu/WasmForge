// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Misc/Guid.h"

struct FFortniteMainInterchangePipelineObjectVersion
{
	// Not instantiable.
	FFortniteMainInterchangePipelineObjectVersion() = delete;

	enum Type
	{
		InitialVersion,

		// Interchange Move generic animation pipeline property bAddCurveMetadataToSkeleton to the generic shared skeletalmesh and animation pipeline
		InterchangeAddCurveMetadataToSkeletonPropertyMove,

		InterchangeAddFrameAlignmentGenericAnimationPipelineConfig,

		// -----<new versions can be added above this line>-------------------------------------------------
		VersionPlusOne,
		LatestVersion = VersionPlusOne - 1
	};

	// The GUID for this custom version number
	INTERCHANGEPIPELINES_API const static FGuid GUID;
};
