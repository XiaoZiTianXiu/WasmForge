// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "Framework/Commands/UIAction.h"
#include "Templates/SharedPointer.h"
#include "UObject/NameTypes.h"

#define UE_API DOODLEEDITOR_API

class FName;
class SWidget;

namespace UE::Doodle
{

class IEditorContext;
class SEditorOverlay;

/** Gets the style set name of UE::Doodle::FEditorStyle */
UE_API FName GetEditorStyleName();

/** What a host gives the button that toggles its doodle overlay */
struct FToggleOverlayButtonArgs
{
	/** Opens or closes the overlay, and tells whether it is open */
	FUIAction ToggleAction;

	/** Returns the host the overlay opens in. Decides which modes the button offers. */
	TDelegate<TSharedPtr<const IEditorContext>()> GetContext;

	/** Returns the overlay while it is open, or null */
	TDelegate<TSharedPtr<SEditorOverlay>()> GetOpenOverlay;
};

/**
 * Makes the button that toggles a doodle overlay, as viewport toolbars show it.
 * With more than one mode, the button gets a menu of modes. Picking one opens the overlay in it.
 */
UE_API TSharedRef<SWidget> MakeToggleOverlayButton(const FToggleOverlayButtonArgs& InArgs);

/** Makes the button that toggles a doodle overlay, as viewport toolbars show it. The action opens or closes the overlay and tells whether it is open. */
UE_API TSharedRef<SWidget> MakeToggleOverlayButton(const FUIAction& InAction);

} // UE::Doodle

#undef UE_API
