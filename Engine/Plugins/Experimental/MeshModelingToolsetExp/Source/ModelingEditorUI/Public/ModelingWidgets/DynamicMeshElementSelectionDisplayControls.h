// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Internationalization/Text.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

class SWidget;

namespace UE::ModelingUI
{

struct FDynamicMeshElementSelectionDisplayControl
{
	FName Name;
	FText Label;
	TSharedRef<SWidget> Widget;
};

/**
 * Mesh element selection display controls, bound to UDynamicMeshElementSelectionUserSettings, in display order: point
 * size, line width, occluded brightness and colors. Shared by the selection overlay and editor mode menus.
 * @param InColorPickerParent widget whose window owns the color pickers. Pass null from a menu: a picker parented to a
 *        menu window would close with the menu as soon as the picker takes focus.
 */
MODELINGEDITORUI_API TArray<FDynamicMeshElementSelectionDisplayControl> MakeDynamicMeshElementSelectionDisplayControls(
	const TSharedPtr<SWidget>& InColorPickerParent);

} // namespace UE::ModelingUI
