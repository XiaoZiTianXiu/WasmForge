// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IWaveformEditorModule.h"
#include "Audio/AudioSpeakers.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Delegates/Delegate.h"
#include "Templates/SharedPointer.h"

class IWaveformEditorInstantiator;
class USoundWave;

namespace WaveformAnalysis
{
	/** Analyzes loudness of a sound wave and sets LUFS/SamplePeakDB values.
	 *  Returns true if a soundwave was analyzed.
	 */
	bool AnalyzeSoundWaveLoudness(UObject* Object, bool bMarkDirty = true);

	/**
	 * GetLUFS channel weights for a wave's imported channel order: each speaker's BS.1770 weight, or W alone for
	 * first-order ambisonics, whose channels are soundfield components rather than speaker feeds.
	 */
	TArray<float> GetLoudnessChannelWeights(const USoundWave& SoundWave, TConstArrayView<EAudioSpeakers> ImportedChannelOrder);
}

class FWaveformEditorModule : public IWaveformEditorModule
{
public:
	virtual void StartupModule() override;
	virtual void ShutdownModule() override;

private:
	virtual void RegisterContentBrowserExtensions(IWaveformEditorInstantiator* Instantiator) override;

	TSharedPtr<IWaveformEditorInstantiator> WaveformEditorInstantiator = nullptr;

	FDelegateHandle OnPostEngineInitHandle;
	FDelegateHandle OnAssetPostImportHandle;
	FDelegateHandle OnSoundBasePreviewHandle;
	FDelegateHandle OnPackageReloadedHandle;
};

