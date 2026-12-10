// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "Engine/EngineBaseTypes.h"

#include "MovieSceneAnimMixerSettings.generated.h"

class UUAFSystem;

UCLASS(config = Engine, defaultconfig, meta=(DisplayName="Anim Mixer"), MinimalAPI)
class UMovieSceneAnimMixerSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	// Default injection site for the anim mixer to use, when no site is specified in their target. Can be overridden with the console variable Sequencer.AnimNext.DefaultInjectionSite
	UPROPERTY(Config, EditAnywhere, Category="Animation", meta = (AllowedType = "FAnimNextAnimGraph"))
	FName DefaultInjectionSite;

	// The default UAF module to use when a mixer is animating a mesh with an AnimNext component
	UPROPERTY(Config, EditAnywhere, Category="Module")
	TSoftObjectPtr<UUAFSystem> DefaultUAFModule = nullptr;

	// Which phase the mixer takes over when a character's animation graph has nowhere to inject into.
	// Phases after this one write over the result, so physics and movement corrections still land on
	// top of the sequence.
	UPROPERTY(Config, EditAnywhere, Category="Module")
	TEnumAsByte<ETickingGroup> OutputTakeoverTickGroup = TG_PrePhysics;

	MOVIESCENEANIMMIXER_API virtual FName GetCategoryName() const override;

	

#if WITH_EDITOR
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	
	MOVIESCENEANIMMIXER_API virtual FText GetSectionText() const override;
#endif
	
};
