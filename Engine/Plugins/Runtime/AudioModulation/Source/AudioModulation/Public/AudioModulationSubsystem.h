// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Subsystems/AudioEngineSubsystem.h"

#include "AudioModulationSubsystem.generated.h"

#define UE_API AUDIOMODULATION_API

/**
*  UAudioModulationSubsystem
*/
UCLASS(MinimalAPI)
class UAudioModulationSubsystem : public UAudioEngineSubsystem
{
	GENERATED_BODY()

public:
	UAudioModulationSubsystem() = default;
	virtual ~UAudioModulationSubsystem() override = default;

	//~ Begin USubsystem interface
	UE_API virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	UE_API virtual void Deinitialize() override;
	//~ End USubsystem interface

	// Modulation Parameter Overrides
	void SetModulationParameterClampOverride(const FString& ParameterName, bool bClamp) const;
	void ClearModulationParameterClampOverride(const FString& ParameterName) const;
	void ClearAllModulationParameterClampOverrides() const;

private:
	TMap<FString, bool> ModulationParameterClampOverrides;
};

# undef UE_API
