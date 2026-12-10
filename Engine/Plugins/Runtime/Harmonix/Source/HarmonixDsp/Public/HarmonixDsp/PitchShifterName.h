// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "UObject/NameTypes.h"

#include "PitchShifterName.generated.h"

// struct with detail customization for drop down selection of registered factories
USTRUCT()
struct FPitchShifterName
{
	GENERATED_BODY()

	FPitchShifterName(const FName& InName) : Name(InName) {}
	FPitchShifterName() : Name(NAME_None) {}

	UPROPERTY(EditAnywhere, Category = "Pitch Shifter")
	FName Name;

	operator FName() const { return Name; }
	FPitchShifterName& operator=(const FName& InName)
	{
		Name = InName;
		return *this;
	}

	bool operator==(const FName& InName) const { return Name == InName; }
	bool operator!=(const FName& InName) const { return Name != InName; }
};
