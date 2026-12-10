// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/SharedPointer.h"

class ISlateStyle;

/** Manages the style which provides resources for niagara editor widgets. */
class FCustomizableObjectEditorStyle
{
public:

	// Creates and Registers the plugin SlateStyle
	static void Initialize();

	// Unregisters the plugin SlateStyle
	static void Shutdown();

	/** @return The Slate style set for niagara editor widgets */
	static const ISlateStyle& Get();

	static FName GetStyleSetName();
	static FString RelativePathToPluginPath(const FString& RelativePath, const ANSICHAR* Extension);


private:

	// Creates the plugin style
	static TSharedRef< class FSlateStyleSet > Create();

private:

	static TSharedPtr< class FSlateStyleSet > CustomizableObjectEditorStyleInstance;
};
