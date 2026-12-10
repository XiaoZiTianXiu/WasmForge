// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Audio/Formats/InterchangeAudioTranslator_OGG.h"

#include "Audio/Formats/InterchangeAudioFormatsPrivate.h"
#include "HAL/IConsoleManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(InterchangeAudioTranslator_OGG)

TArray<FString> UInterchangeAudioTranslator_OGG::GetSupportedFormats() const
{
	using namespace UE::Interchange::Audio;

	TArray<FString> Formats;
#if WITH_SNDFILE_IO
	const IConsoleVariable* CVarFormatEnabled_OGG = IConsoleManager::Get().FindConsoleVariable(*FAudioFormatCVarNames::GetAudioFormatCVarName_OGG());
	const bool bFormatEnabled_OGG = CVarFormatEnabled_OGG && CVarFormatEnabled_OGG->GetBool();
	if(bFormatEnabled_OGG)
	{
		Formats.Add(TEXT("ogg;OGG Vorbis bitstream format "));
	}
#endif
	return Formats;
}
