// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AjaMediaDefinitions.h"

#include "AJALib.h"

namespace UE::AjaMedia
{
	FAjaMediaHDROptions MakeAjaMediaHDROptions(const AJA::FAjaHDROptions& HDROptions)
	{
		FAjaMediaHDROptions HDRMetadata;

		HDRMetadata.Gamut = (EAjaHDRMetadataGamut)HDROptions.Gamut;
		HDRMetadata.EOTF = (EAjaHDRMetadataEOTF)HDROptions.EOTF;

		return HDRMetadata;
	}

	AJA::FAjaHDROptions MakeAjaHDROptions(const FAjaMediaHDROptions& HDROptions)
	{
		AJA::FAjaHDROptions HDRMetadata;

		HDRMetadata.Gamut = (AJA::EAjaHDRMetadataGamut)HDROptions.Gamut;
		HDRMetadata.EOTF = (AJA::EAjaHDRMetadataEOTF)HDROptions.EOTF;

		return HDRMetadata;
	}
}
