// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Audio/Formats/InterchangeAudioTranslator_WAV.h"

#include "Audio/Formats/InterchangeAudioFormatsPrivate.h"
#include "HAL/IConsoleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeAudioTranslator_WAV)

TArray<FString> UInterchangeAudioTranslator_WAV::GetSupportedFormats() const
{
	using namespace UE::Interchange::Audio;

	TArray<FString> Formats;
	const IConsoleVariable* CVarFormatEnabled_WAV = IConsoleManager::Get().FindConsoleVariable(*FAudioFormatCVarNames::GetAudioFormatCVarName_WAV());
	const bool bFormatEnabled_WAV = CVarFormatEnabled_WAV && CVarFormatEnabled_WAV->GetBool();
	if(bFormatEnabled_WAV)
	{
		Formats.Add(TEXT("wav;Wave Audio File"));
	}
	return Formats;
}
