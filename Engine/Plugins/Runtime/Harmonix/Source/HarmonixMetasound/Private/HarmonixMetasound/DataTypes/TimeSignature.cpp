// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HarmonixMetasound/DataTypes/TimeSignature.h"

#include "MetasoundDataTypeRegistrationMacro.h"

#include "HarmonixMidi/BarMap.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(TimeSignature)

bool UTimeSignatureBlueprintLibrary::IsTimeSignature(const FMetaSoundOutput& Output)
{
	return Output.IsType<FTimeSignature>();
}

FTimeSignature UTimeSignatureBlueprintLibrary::GetTimeSignature(const FMetaSoundOutput& Output, bool& Success)
{
	FTimeSignature TimeSignature;
	Success = Output.Get(TimeSignature);
	return TimeSignature;
}


REGISTER_METASOUND_DATATYPE(FTimeSignature, "TimeSignature")
