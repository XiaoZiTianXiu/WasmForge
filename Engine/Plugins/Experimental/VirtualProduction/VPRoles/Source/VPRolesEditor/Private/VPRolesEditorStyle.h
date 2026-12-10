// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Styling/SlateStyle.h"

class FVPRolesEditorStyle
{
public:
	/** Initialize the style. */
	static void Initialize();
	/** Unregister the style. */
	static void Shutdown();
	/** The Slate style set for VP Roles */
	static const ISlateStyle& Get();
	/** Get the style set name. */
	static FName GetStyleSetName();

private:
	/** Initializes the singleton and sets the buttons used by the vp roles widget.  */
	static TSharedRef<class FSlateStyleSet> Create();

private:
	/** Singleton instance of the style. */
	static TSharedPtr<class FSlateStyleSet> StyleInstance;
};