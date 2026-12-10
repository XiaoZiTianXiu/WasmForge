// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "SVGData.h"
#include "SVGImporterSettings.generated.h"

UCLASS(config=Engine, meta=(DisplayName="SVG Importer"))
class USVGImporterSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	USVGImporterSettings();

	ESVGSplineConversionQuality GetSplineConversionQuality() const { return SplineConversionQuality; }

private:
	/**
	 * The quality used to convert SVG Spline Data into poly lines
	 */
	UPROPERTY(Config, EditAnywhere, Category="SVG")
	ESVGSplineConversionQuality SplineConversionQuality = ESVGSplineConversionQuality::VeryHigh;
};
