// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"

namespace AudioWidgets { class FAudioAnalyzerRack; }

class FSpawnTabArgs;
class SDockTab;
class SWidget;
class USoundSubmix;

namespace UE::Audio::Insights
{
	class FSubmixAudioAnalyzerRack : public TSharedFromThis<FSubmixAudioAnalyzerRack>
	{
	public:
		FSubmixAudioAnalyzerRack(TWeakObjectPtr<USoundSubmix> InSoundSubmix);
		virtual ~FSubmixAudioAnalyzerRack();

		TSharedRef<SWidget> MakeWidget(TSharedRef<SDockTab> InOwnerTab, const FSpawnTabArgs& InSpawnTabArgs);

		void RebuildAudioAnalyzerRack(TWeakObjectPtr<USoundSubmix> InSoundSubmix);

	private:
		void CleanupAudioAnalyzerRack();

		TSharedRef<AudioWidgets::FAudioAnalyzerRack> AudioAnalyzerRack;
		TWeakObjectPtr<USoundSubmix> SoundSubmix;
	};
} // namespace UE::Audio::Insights
