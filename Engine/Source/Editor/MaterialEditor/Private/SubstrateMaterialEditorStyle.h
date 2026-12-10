// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/ISlateStyle.h"
#include "Styling/SlateStyle.h"

class FSubstrateMaterialEditorStyle
{
public:
	static void Initialize();
	static void Shutdown();

	static FName GetStyleSetName();
	static const ISlateStyle& Get();

	static FLinearColor GetColor(const FName& InName);
	static const FSlateBrush* GetBrush(const FName& InName);

private:
	static TSharedPtr<FSlateStyleSet> StyleInstance;

	static TSharedRef<FSlateStyleSet> Create();

	static void SetupLayerViewStyles(const TSharedRef<FSlateStyleSet>& Style);
	static void SetupTextStyles(const TSharedRef<FSlateStyleSet>& Style);
};
