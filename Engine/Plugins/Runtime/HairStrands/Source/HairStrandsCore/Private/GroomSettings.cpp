// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GroomSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GroomSettings)


FArchive& operator<<(FArchive& Ar, FGroomBuildSettings& Settings)
{
	Ar << Settings.bOverrideGuides;
	Ar << Settings.bRandomizeGuide;
	Ar << Settings.HairToGuideDensity;
	Ar << Settings.InterpolationQuality;
	Ar << Settings.InterpolationDistance;
	Ar << Settings.bRandomizeGuide;
	Ar << Settings.bUseUniqueGuide;

	return Ar;
}

