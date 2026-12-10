// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataLinkPinBuilder.h"

FDataLinkPinParameters::FDataLinkPinParameters(FDataLinkPin& InPin)
	: Pin(InPin)
{
}

FDataLinkPinParameters& FDataLinkPinParameters::SetDisplayName(FText&& InPinDisplayName)
{
	Pin.DisplayName = MoveTemp(InPinDisplayName);
	return *this;
}

FDataLinkPinParameters& FDataLinkPinParameters::SetStruct(const UScriptStruct* InPinStruct)
{
	Pin.Struct = InPinStruct;
	return *this;
}

FDataLinkPinBuilder::FDataLinkPinBuilder(TArray<FDataLinkPin>& OutPins)
	: Pins(OutPins)
{
}

void FDataLinkPinBuilder::AddCapacity(int32 InNumToAdd)
{
	Pins.Reserve(Pins.Num() + InNumToAdd);
}

FDataLinkPinParameters FDataLinkPinBuilder::Add(FName InPinName)
{
	checkf(!Pins.Contains(InPinName), TEXT("Pin Name '%s' already exists! Should be unique"), *InPinName.ToString());
	return FDataLinkPinParameters(Pins.Emplace_GetRef(InPinName));
}
