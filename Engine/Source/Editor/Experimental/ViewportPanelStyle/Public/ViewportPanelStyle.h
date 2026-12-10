// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"

class FSlateStyleSet;
class ISlateStyle;

/**
 * Slate style set shared by interactive-tool widgets.
 *
 * Owns the brushes and check-box styles consumed by ModelessTools widgets
 * (SModelessToolPalette and friends) as well as other consumers that
 * want to share the same visual identity (eg MeshTerrainMode's modifier
 * disambiguation chooser). Brush construction mirrors the MeshTerrainMode
 * submode palette so consumers share visual identity.
 *
 * Lives in its own engine module so consumers (ModelessTools, MeshTerrainMode,
 * etc.) can depend on the styling without taking a dependency on the modeless
 * tools framework itself.
 */
class FViewportPanelStyle
{
public:
	/** Register the style set with the Slate style registry. */
	static VIEWPORTPANELSTYLE_API void Initialize();

	/** Unregister and tear down the style set. */
	static VIEWPORTPANELSTYLE_API void Shutdown();

	/** Access the registered style set. May be null before Initialize / after Shutdown. */
	static VIEWPORTPANELSTYLE_API TSharedPtr<class ISlateStyle> Get();

	/** Stable name for the registered style set. */
	static VIEWPORTPANELSTYLE_API FName GetStyleSetName();

private:
	static TSharedPtr<class FSlateStyleSet> StyleSet;
};
