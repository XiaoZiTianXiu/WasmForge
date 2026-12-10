// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/SharedPointer.h"

class SWidget;

namespace UE::UAF::Editor
{


/**
 * Experimental. May be removed / relocated whenever we switch to the future generic content
 * browser IAssetPreviewCustomization API.
 *
 * Extensions are used to add asset-specific UI elements to otherwise generic asset previews.
 * Ex: Curves / Camera Controls / Root Motion Controls, to a timeline asset preview.
 * While an asset may have a specific extensions, the extensions themselves may be resusable.
 * 
 * This extension interface may contain endpoints not all asset previews care about.
 * If this becomes unwieldy, we can support extension sub-interfaces. Not needed now.
 */
class IUAFPreviewExtension : public TSharedFromThis<IUAFPreviewExtension>
{
public:

	virtual ~IUAFPreviewExtension() = default;

	/** Called once when the extension is registered. */
	virtual void OnRegistered() {}

	/** Called whenever the preview swaps to a new asset (Timeline->GetCurrentAsset() is freshly set) */
	virtual void OnAssetChanged() {}

	/** Called every Slate frame while the preview widget is alive. */
	virtual void Tick(float InDeltaSeconds) {}

	/** Returns the toggle button widget to add to the control bar's button row, or null. */
	virtual TSharedPtr<SWidget> BuildToggleButton() { return nullptr; }

	/** Returns the expansion panel widget, or null if this extension contributes no panel. */
	virtual TSharedPtr<SWidget> BuildExpansionPanel() { return nullptr; }

	/** Specific to timeline previews. If the extension should be overlaid with current playback position. */
	virtual bool WantsPlaybackPositionOverlay() const { return false; }
};


} // namespace UE::UAF::Editor
