// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Audio/Formats/InterchangeAudioTranslator_AIFF.h"

#include "Audio/Formats/InterchangeAudioFormatsPrivate.h"
#include "HAL/IConsoleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeAudioTranslator_AIFF)

TArray<FString> UInterchangeAudioTranslator_AIFF::GetSupportedFormats() const
{
	using namespace UE::Interchange::Audio;

	TArray<FString> Formats;
#if WITH_SNDFILE_IO
	const IConsoleVariable* CVarFormatEnabled_AIFF = IConsoleManager::Get().FindConsoleVariable(*FAudioFormatCVarNames::GetAudioFormatCVarName_AIFF());
	const bool bFormatEnabled_AIFF = CVarFormatEnabled_AIFF && CVarFormatEnabled_AIFF->GetBool();
	if(bFormatEnabled_AIFF)
	{
		Formats.Add(TEXT("aiff;Audio Interchange File Format"));
	}
#endif
	return Formats;
}
