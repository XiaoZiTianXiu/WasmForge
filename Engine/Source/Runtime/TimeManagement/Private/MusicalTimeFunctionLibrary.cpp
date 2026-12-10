// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MusicalTimeFunctionLibrary.h"
#include "Misc/MusicalTime.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MusicalTimeFunctionLibrary)

bool UMusicalTimeFunctionLibrary::IsValid(const FMusicalTime& InMusicalTime)
{
	return InMusicalTime.IsValid();
}

float UMusicalTimeFunctionLibrary::FractionalBeatsInBar(const FMusicalTime& InMusicalTime)
{
	return InMusicalTime.FractionalBeatInBar();
}
	
float UMusicalTimeFunctionLibrary::FractionalBars(const FMusicalTime& InMusicalTime)
{
	return InMusicalTime.FractionalBar();
}
	
void UMusicalTimeFunctionLibrary::BarAndBeat(const FMusicalTime& InMusicalTime, int& OutBar, float& OutFractionalBeatInBar)
{
	OutBar = InMusicalTime.Bar;
	OutFractionalBeatInBar = InMusicalTime.FractionalBeatInBar();
}
