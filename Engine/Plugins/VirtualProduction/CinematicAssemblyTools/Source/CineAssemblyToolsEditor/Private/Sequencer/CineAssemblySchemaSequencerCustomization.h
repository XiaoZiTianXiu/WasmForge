// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "SequencerCustomizationManager.h"

/**
 * Sequencer customization applied when a UCineAssembly is the focused sequence in a Schema window
 */
class FCineAssemblySchemaSequencerCustomization : public ISequencerCustomization
{
public:
	FCineAssemblySchemaSequencerCustomization();

	virtual void RegisterSequencerCustomization(FSequencerCustomizationBuilder& Builder) override;
	virtual void UnregisterSequencerCustomization() override;

private:
	ESequencerPasteSupport OnPaste();

	/** Customizations inherited from ULevelSequence that should be applied alongside this customization. */
	TArray<TUniquePtr<ISequencerCustomization>> BaseCustomizations;
};
