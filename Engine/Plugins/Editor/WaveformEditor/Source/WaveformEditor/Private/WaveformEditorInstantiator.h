// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IWaveformEditorInstantiator.h"
#include "Templates/SharedPointer.h"

class USoundWave;
struct FToolMenuContext;

class FWaveformEditorInstantiator : public IWaveformEditorInstantiator,  public TSharedFromThis<FWaveformEditorInstantiator>
{
public:
	virtual void ExtendContentBrowserSelectionMenu() override;
	
	// Registers using a delegate as the default editor for soundwave assets without main engine referencing waveform plugin in Sound Wave Asset Definition
	virtual void RegisterAsSoundwaveEditor() override;
	virtual ~FWaveformEditorInstantiator() = default;

private:
	virtual void CreateWaveformEditor(TArray<USoundWave*> SoundWavesToEdit) override;
	void ExecuteReImportAndOverwriteTransformations(const FToolMenuContext& MenuContext);
	bool CanSoundWaveBeOpenedInEditor(const USoundWave* SoundWaveToEdit);
	void DisplayErrorDialog(const FText& ErrorMessage) const;
};