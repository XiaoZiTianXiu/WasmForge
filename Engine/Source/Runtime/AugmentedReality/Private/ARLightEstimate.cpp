// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "ARLightEstimate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ARLightEstimate)

//
//
//
void UARBasicLightEstimate::SetLightEstimate(float InAmbientIntensityLumens, float InColorTemperatureKelvin)
{
	AmbientIntensityLumens = InAmbientIntensityLumens;
	AmbientColorTemperatureKelvin = InColorTemperatureKelvin;
	AmbientColor = 	FLinearColor::MakeFromColorTemperature(GetAmbientColorTemperatureKelvin());
}

void UARBasicLightEstimate::SetLightEstimate(FVector InRGBScaleFactor, float InPixelIntensity)
{
	// Try to convert ARCore average pixel intensity to lumen and set the color tempature to pure white.
	AmbientIntensityLumens = InPixelIntensity / 0.18f * 1000;
	AmbientColor = FLinearColor(InRGBScaleFactor);
	
	// TODO: Try to convert ambient color to color tempature?
}

void UARBasicLightEstimate::SetLightEstimate(float InColorTemperatureKelvin, FLinearColor InAmbientColor)
{
	AmbientColorTemperatureKelvin = InColorTemperatureKelvin;
	AmbientColor = InAmbientColor;
}

float UARBasicLightEstimate::GetAmbientIntensityLumens() const
{
	return AmbientIntensityLumens;
}

float UARBasicLightEstimate::GetAmbientColorTemperatureKelvin() const
{
	return AmbientColorTemperatureKelvin;
}

FLinearColor UARBasicLightEstimate::GetAmbientColor() const
{
	return AmbientColor;
}

