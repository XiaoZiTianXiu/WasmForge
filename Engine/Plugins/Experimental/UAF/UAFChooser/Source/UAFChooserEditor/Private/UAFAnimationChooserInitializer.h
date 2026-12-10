// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "ChooserInitializer.h"
#include "ChooserPlayerTraitData.h"

#include "UAFAnimationChooserInitializer.generated.h"

USTRUCT(DisplayName="UAF Animation Chooser", meta = (ToolTip="A ChooserTable for use with the ChooserPlayer UAF Trait.\nReturns any type of Asset which has a registered UAF Graph Factory."))
struct FUAFAnimationChooserInitializer : public FChooserInitializer
{
	GENERATED_BODY()
	virtual void InitializeSignature(UChooserSignature* Chooser) const override;
	virtual UClass* OverrideClass(UClass* Class) const override;

	UPROPERTY(EditAnywhere, Category = "Shared Variables")
	TArray<TObjectPtr<UUAFSharedVariables>> SharedVariablesAssets;

	UPROPERTY(EditAnywhere, Category = "Shared Variables", meta = (DisplayName = "Native Shared Variables", CustomWidget = "UAFNativeSharedVariablesStruct"))
	TArray<TObjectPtr<const UScriptStruct>> SharedVariablesStructs;
};
