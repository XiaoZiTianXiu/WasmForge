// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SoundSourceBusDetails.h"
#include "Sound/SoundWave.h"

#include "DetailLayoutBuilder.h"

#define LOCTEXT_NAMESPACE "FSoundSourceBusDetails"

TSharedRef<IDetailCustomization> FSoundSourceBusDetails::MakeInstance()
{
	return MakeShareable(new FSoundSourceBusDetails);
}

void FSoundSourceBusDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	// Hide details of sound base that aren't relevant for buses
	DetailBuilder.HideCategory("Waveform Processing");
	DetailBuilder.HideProperty("Pitch", USoundWave::StaticClass());
}

#undef LOCTEXT_NAMESPACE
