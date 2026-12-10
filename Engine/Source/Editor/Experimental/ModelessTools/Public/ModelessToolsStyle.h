// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"

class FSlateStyleSet;
class ISlateStyle;
struct FSlateBrush;

/**
 * Slate style set owning brushes and button styles for the modeless tool
 * surfaces. Currently provides the Accept/Cancel/Complete pill button style
 * and the trio of icons used by those buttons -- duplicated from
 * MeshTerrainModeStyle's "MeshTerrainMode.DetailsViewToolShutdown" plus
 * "ToolShutdown.Accept" / "ToolShutdown.AcceptDisabled" / "ToolShutdown.Cancel"
 * because those are registered inside the MeshTerrainMode plugin and are not
 * reachable from engine code without taking a plugin dependency.
 *
 * Keep entry names ("Modeless.ToolShutdown.*") parallel to mesh-terrain's so a
 * future consolidation into a shared style set is a name-rename.
 */
class FModelessToolsStyle
{
public:
	static MODELESSTOOLS_API void Initialize();
	static MODELESSTOOLS_API void Shutdown();
	static MODELESSTOOLS_API TSharedPtr<class ISlateStyle> Get();
	static MODELESSTOOLS_API FName GetStyleSetName();

	static MODELESSTOOLS_API const FSlateBrush* GetBrush(FName PropertyName, const ANSICHAR* Specifier = nullptr);

private:
	static TSharedPtr<class FSlateStyleSet> StyleSet;
};
