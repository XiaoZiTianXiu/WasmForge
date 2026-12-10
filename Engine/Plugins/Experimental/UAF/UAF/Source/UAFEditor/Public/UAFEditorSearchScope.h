// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Textures/SlateIcon.h"

#include "UAFEditorSearchScope.generated.h"

/**
 * Shared search scope enum used by UAF editor search/find tools
 * (UAnimNextAssetFindReplaceVariables, SFindInAnimNextRigVMAsset).
 *
 * Lives in the UAFEditor module so consumers don't need to depend on the
 * variables find/replace processor header for the scope type.
 */
UENUM()
enum class ESearchScope : uint8
{
	Global UMETA(DisplayName = "Project", ToolTip = "Search across all UAF assets in the project"),
	Workspace UMETA(DisplayName = "Workspace", ToolTip = "Search within the currently open workspace and its referenced assets"),
	Asset UMETA(DisplayName = "Asset", ToolTip = "Search only within the currently focused asset")
};

namespace UE::UAF::Editor
{
	/** Returns the slate icon used to represent the given search scope in toolbars and combo buttons. */
	FSlateIcon GetIconFromSearchScope(ESearchScope InSearchScope);
}
