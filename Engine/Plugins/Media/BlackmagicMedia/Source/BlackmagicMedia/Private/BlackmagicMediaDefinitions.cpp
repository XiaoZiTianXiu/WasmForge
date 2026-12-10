// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlackmagicMediaDefinitions.h"

#include "BlackmagicLib.h"

namespace UE::BlackmagicMedia
{
	FBlackmagicMediaHDROptions MakeBlackmagicMediaHDROptions(const BlackmagicDesign::FHDRMetaData& HDROptions)
	{
		FBlackmagicMediaHDROptions HDRMetadata;

		switch (HDROptions.ColorSpace)
		{
		case BlackmagicDesign::EHDRMetaDataColorspace::Rec601:
			// Fallthrough
		case BlackmagicDesign::EHDRMetaDataColorspace::Rec709:
			HDRMetadata.Gamut = EBlackmagicHDRMetadataGamut::Rec709;
			break;
		case BlackmagicDesign::EHDRMetaDataColorspace::Rec2020:
			HDRMetadata.Gamut = EBlackmagicHDRMetadataGamut::Rec2020;
			break;
		}

		HDRMetadata.EOTF = (EBlackmagicHDRMetadataEOTF)HDROptions.EOTF;

		return HDRMetadata;
	}

	BlackmagicDesign::FHDRMetaData MakeBlackmagicHDROptions(const FBlackmagicMediaHDROptions& HDROptions)
	{
		BlackmagicDesign::FHDRMetaData HDRMetadata;

		switch (HDROptions.Gamut)
		{
		case EBlackmagicHDRMetadataGamut::Rec709:
			HDRMetadata.ColorSpace = BlackmagicDesign::EHDRMetaDataColorspace::Rec709;
			break;
		case EBlackmagicHDRMetadataGamut::Rec2020:
			HDRMetadata.ColorSpace = BlackmagicDesign::EHDRMetaDataColorspace::Rec2020;
			break;
		}

		HDRMetadata.EOTF = (BlackmagicDesign::EHDRMetaDataEOTF)HDROptions.EOTF;

		return HDRMetadata;
	}
}
