// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

#define UE_API UAFEDITOR_API

class FUAFStyle final : public FSlateStyleSet
{
public:
	static UE_API FUAFStyle& Get();

private:
	UE_API FUAFStyle();
	UE_API ~FUAFStyle();

	// Resolve path relative to plugin's resources directory
	static UE_API FString InResources(const FString& RelativePath);

	UE_API void SetClassIcons();

	UE_API void SetVariablesOutlinerStyles();
	
	UE_API void SetTraitStyles();
	
	UE_API void SetAssetWizardStyles();

	UE_API void SetSetBindingStyles();

	UE_API void SetBindableValueStyles();

	UE_API void SetBlendProfileStyles();
};

#undef UE_API
