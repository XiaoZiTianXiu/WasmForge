// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "IAudioMixerGeneratorSource.h"
#include "IAudioParameterTransmitter.h"
#include "StandardEventSubscribers/SubsonicEventSubscriberBase.h"
#include "StandardEventSubscribers/SubsonicRelay.h"
#include "SubsonicExecutor.h"
#include "SubsonicGeneratorSourceParameterStore.h"
#include "SubsonicSubscriberDataStore.h"
#include "Tickable.h"
#include "UObject/WeakObjectPtrTemplates.h"

#include "SubsonicGeneratorSourceSubscriber.generated.h"

// Forward Declarations
class USoundBase;
class USoundWave;
namespace Audio { class FMixerDevice; }

#define UE_API SUBSONICENGINE_API

namespace UE::Subsonic
{
	class FSubsonicGenerator;

	// A source that is no longer addressable from actions but still playing.
	// Paired with its generator so ClearStaleSounds can check completion.
	struct FReleasedSource
	{
		TSharedPtr<Audio::IAudioMixerGeneratorSource> Source;
		TSharedPtr<FSubsonicGenerator> Generator;
	};

	struct FInstanceSources
	{
		// Currently addressable generator source via handle
		TSharedPtr<Audio::IAudioMixerGeneratorSource> ActiveSource;

		// Sources no longer addressable from actions but actively playing.
		TArray<FReleasedSource> ReleasedSources;

		// The active generator, shared with the relay command queue so that built-in DSP
		// SetParameters commands can target it directly on the render thread.
		TSharedPtr<FSubsonicGenerator> Generator;

		// Parameter transmitter paired with Generator via the MetaSound DataChannel router
		// (matched by InstanceID). Null on the wave-only path; null when graph not ready.
		TSharedPtr<Audio::IParameterTransmitter> Transmitter;

		// Unique InstanceID assigned at generator creation, threaded into both
		// CreateSoundGenerator's FSoundGeneratorInitParams::InstanceID and
		// CreateParameterTransmitter's FParameterTransmitterInitParams::InstanceID so the
		// Router pairs them on the same DataChannel.
		uint64 InstanceID = 0;

		// SoundBase that produced Generator + Transmitter. Held weakly so a destroyed action
		// doesn't keep the asset alive; needed at ApplyParameters time for game-thread
		// Sound->InitParameters proxy-creation calls.
		TWeakObjectPtr<USoundBase> Sound;

		// Local source parameter store housing all mutable source parameters.
		FGeneratorSourceParameterStore ParameterStore;

		// Splits ParameterStore into DSP entries (built-in handler names not overridden by a
		// MetaSound graph input) and graph-input entries; dispatches each bucket to its
		// thread - DSP via the relay (render thread), graph inputs via FAudioThread to the
		// transmitter.
		void ApplyParameters(FSubsonicRelay& Relay);
	};

	/**
	 * Interface to GeneratorSource playback Subsonic implementation.
	 */
	UCLASS()
	class USubsonicGeneratorSourceSubscriber final : public USubsonicEventSubscriberBase, public FTickableGameObject
	{
		GENERATED_BODY()

	public:
		using FExecutorScopeKey = Core::FExecutorScopeKey;
		using FCollectionHandle = Core::FCollectionHandle;

		USubsonicGeneratorSourceSubscriber();

		//~ Begin USubsystem interface
		virtual void Initialize(FSubsystemCollectionBase& Collection) override;
		virtual void Deinitialize() override;
		//~ End USubsystem interface

		virtual void OnCollectionRegistered(const FCollectionHandle& InEvent) override;
		virtual void OnCollectionUnregistered(const FCollectionHandle& InEvent) override;

		virtual void OnExecutorRegistered(const Core::FSubsonicExecutor& InExecutor) override;
		virtual void OnExecutorUnregistered(const Core::FSubsonicExecutor& InExecutor) override;

		void PlaySound(FName Name, USoundWave& Sound, const FGeneratorSourceParameterStore& Params, bool bReleaseExisting = true);
		void PlaySound(const FExecutorScopeKey& InKey, FName Name, USoundWave& Sound, const FGeneratorSourceParameterStore& Params, bool bReleaseExisting = true);

		void StopSound(FName Name);
		void StopSound(const FExecutorScopeKey& InKey, FName Name);

#if WITH_EDITOR
		UE_API void SetParameters(FName SourceName, FGeneratorSourceParameterStore Params);
		UE_API void SetParameters(const FExecutorScopeKey& InKey, FName SourceName, FGeneratorSourceParameterStore Params);
#endif // WITH_EDITOR

		// FTickableGameObject interface
		virtual void Tick(float DeltaTime) override;
		virtual bool IsTickableInEditor() const override { return true; }
		virtual TStatId GetStatId() const override;

	private:
		TSharedRef<FSubsonicRelay> Relay;

		Core::TSubscriberDataStore<FInstanceSources> SourcesDataStore;
	};
} // namespace UE::Subsonic
#undef UE_API
