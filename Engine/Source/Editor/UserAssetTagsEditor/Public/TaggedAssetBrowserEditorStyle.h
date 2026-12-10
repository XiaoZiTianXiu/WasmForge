// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Styling/SlateStyle.h"

/** Manages the style which provides resources for niagara editor widgets. */
class FTaggedAssetBrowserEditorStyle : public FSlateStyleSet
{
public:
	static void Register();
	static void Unregister();
	static void Shutdown();

	/** reloads textures used by slate renderer */
	static void ReloadTextures();

	/** @return The Slate style set for niagara editor widgets */
	static const FTaggedAssetBrowserEditorStyle& Get();

	static void ReinitializeStyle();

private:	
	FTaggedAssetBrowserEditorStyle();

	void InitStyle();
	
	static TSharedPtr<FTaggedAssetBrowserEditorStyle> TaggedAssetBrowserEditorStyle;
};
