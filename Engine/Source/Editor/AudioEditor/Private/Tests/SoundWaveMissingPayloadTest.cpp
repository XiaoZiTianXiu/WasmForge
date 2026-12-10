// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AudioDerivedData.h"
#include "Misc/OutputDevice.h"
#include "Misc/ScopeExit.h"
#include "Sound/SoundWave.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

#include <atomic>

namespace SoundWaveMissingPayloadSpecPrivate
{
	class FAudioLogCapture : public FOutputDevice
	{
	public:
		explicit FAudioLogCapture(const FString& InWaveName)
			: WaveName(InWaveName)
		{
		}

		// The redirector can call this from its logging thread.
		std::atomic<int32> NumParseWarnings = 0;
		std::atomic<int32> NumAudioErrors = 0;

		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if ((Category != TEXT("LogAudio") && Category != TEXT("LogAudioDerivedData")) || !FCString::Strstr(Message, *WaveName))
			{
				return;
			}

			const ELogVerbosity::Type Level = static_cast<ELogVerbosity::Type>(Verbosity & ELogVerbosity::VerbosityMask);
			if (Level <= ELogVerbosity::Error)
			{
				++NumAudioErrors;
			}
			else if (Level == ELogVerbosity::Warning && FCString::Strstr(Message, TEXT("failed to parse as a wave")))
			{
				++NumParseWarnings;
			}
		}

		virtual bool CanBeUsedOnMultipleThreads() const override
		{
			return true;
		}

	private:
		FString WaveName;
	};
}

BEGIN_DEFINE_SPEC(
	FSoundWaveMissingPayloadSpec,
	TEXT("Audio.Editor.SoundWaveMissingPayload"),
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
END_DEFINE_SPEC(FSoundWaveMissingPayloadSpec)

void FSoundWaveMissingPayloadSpec::Define()
{
	// A cook fails on any error, so one creator wave with a bad source payload must not take the whole cook down.
	It(TEXT("builds compressed data for a wave with no source payload without logging an error"), [this]()
	{
		// Not suppressed as expected messages: suppression rewrites their verbosity before any output device sees it.
		const FName WaveName = MakeUniqueObjectName(GetTransientPackage(), USoundWave::StaticClass(), TEXT("SW_MissingPayload"));
		TStrongObjectPtr<USoundWave> Wave(NewObject<USoundWave>(GetTransientPackage(), WaveName));
		Wave->NumChannels = 1;
		Wave->SetSampleRate(48000);

		SoundWaveMissingPayloadSpecPrivate::FAudioLogCapture Capture(WaveName.ToString());
		GLog->AddOutputDevice(&Capture);
		ON_SCOPE_EXIT
		{
			GLog->RemoveOutputDevice(&Capture);
		};

		const FPlatformAudioCookOverrides* Overrides = USoundWave::GetPlatformCompressionOverridesForCurrentPlatform();
		const FName HashedFormat = USoundWave::GetPlatformSpecificFormat(Audio::NAME_PCM, Overrides);
		// Held through the interface, like the DDC holds it: the compressor's own destructor isn't exported.
		const TUniquePtr<FDerivedDataPluginInterface> Compressor(
			new FDerivedAudioDataCompressor(Wave.Get(), Audio::NAME_PCM, HashedFormat, Overrides, USoundWave::GetRunningPlatform()));
		TArray<uint8> Cooked;
		Compressor->Build(Cooked);
		GLog->Flush();

		TestEqual(TEXT("Parse failures logged as warnings"), Capture.NumParseWarnings.load(), 1);
		TestEqual(TEXT("Audio errors logged"), Capture.NumAudioErrors.load(), 0);
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
