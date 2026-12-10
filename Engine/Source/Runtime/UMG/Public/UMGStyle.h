// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateStyle.h"

/**  */
class FUMGStyle
{
public:

	static UMG_API void Initialize();

	static UMG_API void Shutdown();

	/** reloads textures used by slate renderer */
	static UMG_API void ReloadTextures();

	/** @return The Slate style set for the UMG Style */
	static UMG_API const ISlateStyle& Get();

	static UMG_API FName GetStyleSetName();

private:

	static TSharedRef< class FSlateStyleSet > Create();

private:

	static TSharedPtr< class FSlateStyleSet > UMGStyleInstance;
};
