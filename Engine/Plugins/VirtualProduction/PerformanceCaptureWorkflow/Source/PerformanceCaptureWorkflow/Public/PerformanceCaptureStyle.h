// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateStyle.h"

class ISlateStyle;
struct FSlateBrush;

/**  */
class FPerformanceCaptureStyle
{
public:

	static void Initialize();

	static void Shutdown();

	/** reloads textures used by slate renderer */
	static void ReloadTextures();

	/** @return The Slate style set for the editor */
	static const ISlateStyle& Get();

	static FName GetStyleSetName();

	static FColor TypeColor;


private:

	static TSharedRef< class FSlateStyleSet > Create();
	
	static TSharedPtr< class FSlateStyleSet > StyleInstance;
};
