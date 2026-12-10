// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"
#include "Styling/SlateStyleRegistry.h"

#define UE_API UVEDITORTOOLS_API

/**
 * Slate style set for UV Editor
 */
class FUVEditorStyle
	: public FSlateStyleSet
{
public:
	static UE_API FName StyleName;

	/** Access the singleton instance for this style set */
	static UE_API FUVEditorStyle& Get();

private:

	UE_API FUVEditorStyle();
	UE_API ~FUVEditorStyle();
};

#undef UE_API
