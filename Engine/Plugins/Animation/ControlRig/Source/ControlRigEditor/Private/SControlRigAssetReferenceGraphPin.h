// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SGraphPin.h"
#include "EdGraphUtilities.h"
#include "ControlRigAssetReference.h"

class SComboButton;
class SWidget;
class UEdGraphPin;

/**
 * Graph-pin value widget for FControlRigAssetStrongReference / FControlRigAssetSoftReference
 * literals on K2 (Blueprint / Editor Utility Widget) graphs.
 *
 * The details-panel customization (FControlRigAssetReferenceDetails) already covers variable
 * defaults, and FControlRigGraphPanelPinFactory covers Control Rig / RigVM graphs. Normal K2
 * graphs had no value widget for these structs, so a function-call or SET pin showed a bare
 * struct pin with no way to pick a rig. This widget closes that gap by reusing the shared
 * SControlRigAssetReferencePicker, so all authoring surfaces share one selection path.
 */
class SControlRigAssetReferenceGraphPin : public SGraphPin
{
public:
	SLATE_BEGIN_ARGS(SControlRigAssetReferenceGraphPin) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj);

protected:
	//~ SGraphPin interface
	virtual TSharedRef<SWidget> GetDefaultValueWidget() override;

private:
	/** Builds the dropdown menu content (the shared asset picker). */
	TSharedRef<SWidget> MakePickerMenu();

	/**
	 * Parses the current pin literal into a soft reference for display, live on each call (no
	 * cached state) so the widget tracks the authoritative pin value across undo/redo and external
	 * edits. Soft parsing never loads the asset, even for a strong-reference pin.
	 */
	FControlRigAssetSoftReference GetDisplayReference() const;

	/** Writes the picked reference back to the pin's default value. */
	void OnReferencePicked(FControlRigAssetSoftReference InReference);

	/** Display text for the combo button, derived from the current selection. */
	FText GetSelectedDisplayName() const;

	/** Full "<class-path> <object-path>" tooltip for the current selection, matching class/object pins. */
	FText GetSelectedTooltip() const;

	/** "Use Selected": adopt the asset currently selected in the Content Browser, if it is a Control Rig. */
	void OnUseSelectedClicked();

	/** "Browse": sync the Content Browser to the currently-referenced asset. */
	void OnBrowseClicked() const;

	/** True when the pin's struct is FControlRigAssetStrongReference (vs the soft variant). */
	bool bIsStrongReference = false;

	TSharedPtr<SComboButton> ComboButton;
};

/**
 * Visual pin factory that supplies SControlRigAssetReferenceGraphPin for the two reference
 * structs on any graph. It deliberately has no UControlRigGraph gate (unlike
 * FControlRigGraphPanelPinFactory): it is registered after that factory, so inside Control Rig
 * graphs the existing factory wins, and this one only fires on K2 graphs where the existing
 * factory bails.
 */
class FControlRigAssetReferencePinFactory : public FGraphPanelPinFactory
{
public:
	virtual TSharedPtr<class SGraphPin> CreatePin(class UEdGraphPin* InPin) const override;
};
