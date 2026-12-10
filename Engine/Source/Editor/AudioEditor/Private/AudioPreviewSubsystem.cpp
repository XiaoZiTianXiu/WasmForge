// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AudioPreviewSubsystem.h"

#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "AudioEditorScriptingUtils.h"
#include "AudioParameter.h"
#include "AudioPreviewLoopWave.h"
#include "Components/AudioComponent.h"
#include "Components/SynthComponent.h"
#include "Editor.h"
#include "HAL/PlatformTime.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundCue.h"
#include "Sound/SoundNode.h"
#include "Sound/SoundWave.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AudioPreviewSubsystem)

namespace UE::Audio::AudioPreviewSubsystem::Private
{
	UAudioComponent* GetPreviewComponent()
	{
		return GEditor ? GEditor->GetPreviewAudioComponent() : nullptr;
	}

	// A node preview plays the editor's transient Sound Cue, rooted at a node that still belongs to its own Sound Cue.
	USoundNode* GetPreviewedNode(const UAudioComponent& PreviewComponent)
	{
		const USoundCue* PlayingCue = Cast<USoundCue>(PreviewComponent.Sound);
		return PlayingCue && PlayingCue == GEditor->PreviewSoundCue ? ToRawPtr(PlayingCue->FirstNode) : nullptr;
	}

	// Asset editors such as the Waveform Editor play on their own preview components rather than the shared voice. Synth-owned
	// components (the Media Player editor's audio) are left out: stopping one directly leaves its synth running silent.
	TArray<UAudioComponent*> GetActiveEditorPreviewComponents(bool bIncludePaused)
	{
		TArray<UAudioComponent*> Active;
		for (TObjectIterator<UAudioComponent> It(RF_ClassDefaultObject | RF_ArchetypeObject, EInternalObjectFlags::Garbage); It; ++It)
		{
			if (It->bIsPreviewSound && It->IsPlaying() && !It->GetOuter()->IsA<USynthComponent>()
				&& (bIncludePaused || It->GetPlayState() != EAudioComponentPlayState::Paused))
			{
				Active.Add(*It);
			}
		}
		return Active;
	}

	bool CheckSoundAcceptsParameter(const TCHAR* FunctionName, const USoundBase& Sound, const FAudioParameter& Parameter, const TCHAR* ParameterTypeName)
	{
		using namespace UE::Audio::EditorScripting;

		TArray<FAudioParameter> DefaultParameters;
		if (Sound.GetAllDefaultParameters(DefaultParameters))
		{
			const bool bHasParameterName = DefaultParameters.ContainsByPredicate([&Parameter](const FAudioParameter& DefaultParameter)
			{
				return DefaultParameter.ParamName == Parameter.ParamName;
			});

			if (!bHasParameterName || !Sound.IsParameterValid(Parameter))
			{
				RaiseError(FunctionName, FString::Printf(TEXT("'%s' has no %s parameter named '%s'"), *ToDisplayPath(&Sound), ParameterTypeName, *Parameter.ParamName.ToString()));
				return false;
			}
			return true;
		}

		// Sound Cue nodes read parameters by name during playback without declaring them.
		if (Sound.IsA<USoundCue>())
		{
			return true;
		}

		RaiseError(FunctionName, FString::Printf(TEXT("'%s' does not accept parameters"), *ToDisplayPath(&Sound)));
		return false;
	}

	bool CheckStartTime(const TCHAR* FunctionName, const USoundBase* Sound, float StartTime, const FString& PreviewDescription)
	{
		using namespace UE::Audio::EditorScripting;

		if (!FMath::IsFinite(StartTime) || StartTime < 0.0f)
		{
			RaiseError(FunctionName, FString::Printf(TEXT("StartTime must be zero or more, got %g"), StartTime));
			return false;
		}

		if (Sound)
		{
			const float Duration = Sound->GetDuration();
			if (Duration > 0.0f && Duration < INDEFINITELY_LOOPING_DURATION && StartTime >= Duration)
			{
				RaiseError(FunctionName, FString::Printf(TEXT("StartTime %g is past the end of %s (%g seconds)"), StartTime, *PreviewDescription, Duration));
				return false;
			}
		}
		return true;
	}

	UAudioComponent* GetPlayingPreviewComponent(const TCHAR* FunctionName)
	{
		using namespace UE::Audio::EditorScripting;

		UAudioComponent* PreviewComponent = GetPreviewComponent();
		if (!PreviewComponent || !PreviewComponent->IsPlaying())
		{
			RaiseError(FunctionName, TEXT("nothing is previewing; call PreviewSound first"));
			return nullptr;
		}
		return PreviewComponent;
	}
}

void UAudioPreviewSubsystem::Deinitialize()
{
	FTSTicker::RemoveTicker(WaitTickerHandle);
	WaitTickerHandle.Reset();

	const TArray<FAudioPreviewWait> Waits = MoveTemp(PendingWaits);
	for (const FAudioPreviewWait& Wait : Waits)
	{
		if (Wait.Result && !Wait.Result->bIsComplete)
		{
			Wait.Result->SetError(TEXT("WaitForPreviewToFinishAsync: the editor is shutting down"));
		}
	}

	Super::Deinitialize();
}

bool UAudioPreviewSubsystem::IsPreviewAvailable() const
{
	return GEditor && GEditor->UseSound();
}

void UAudioPreviewSubsystem::PreviewSound(USoundBase* Sound, float StartTime)
{
	using namespace UE::Audio::EditorScripting;

	if (!Sound)
	{
		RaiseError(TEXT("PreviewSound"), TEXT("Sound must not be null"));
		return;
	}

	if (!CheckCanReadAsset(TEXT("PreviewSound"), Sound))
	{
		return;
	}

	StartPreview(TEXT("PreviewSound"), Sound, nullptr, StartTime, FString::Printf(TEXT("'%s'"), *ToDisplayPath(Sound)));
}

void UAudioPreviewSubsystem::PreviewSoundCueNode(USoundCue* SoundCue, USoundNode* Node, float StartTime)
{
	using namespace UE::Audio::EditorScripting;

	if (!SoundCue || !Node)
	{
		RaiseError(TEXT("PreviewSoundCueNode"), TEXT("SoundCue and Node must not be null"));
		return;
	}

	if (!CheckCanReadAsset(TEXT("PreviewSoundCueNode"), SoundCue))
	{
		return;
	}

	TArray<USoundNode*> CueNodes;
	SoundCue->RecursiveFindAllNodes(SoundCue->FirstNode, CueNodes);
	if (!SoundCue->AllNodes.Contains(Node) && !CueNodes.Contains(Node))
	{
		RaiseError(TEXT("PreviewSoundCueNode"), FString::Printf(TEXT("'%s' is not a node in '%s'"), *Node->GetName(), *ToDisplayPath(SoundCue)));
		return;
	}

	StartPreview(TEXT("PreviewSoundCueNode"), nullptr, Node, StartTime, FString::Printf(TEXT("'%s' in '%s'"), *Node->GetName(), *ToDisplayPath(SoundCue)));
}

void UAudioPreviewSubsystem::StopPreview()
{
	using namespace UE::Audio::AudioPreviewSubsystem::Private;

	if (GEditor)
	{
		GEditor->ResetPreviewAudioComponent();
	}

	for (UAudioComponent* PreviewComponent : GetActiveEditorPreviewComponents(true))
	{
		PreviewComponent->Stop();
		// Stop keeps the paused flag, and the next Play would start paused.
		PreviewComponent->SetPaused(false);
	}
}

bool UAudioPreviewSubsystem::IsPreviewing() const
{
	using namespace UE::Audio::AudioPreviewSubsystem::Private;

	// A paused shared voice still counts, as SetPreviewPaused documents; paused asset editor previews don't.
	const UAudioComponent* PreviewComponent = GetPreviewComponent();
	return (PreviewComponent && PreviewComponent->IsPlaying()) || !GetActiveEditorPreviewComponents(false).IsEmpty();
}

USoundBase* UAudioPreviewSubsystem::GetPreviewSound() const
{
	using namespace UE::Audio::AudioPreviewSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	const UAudioComponent* PreviewComponent = GetPreviewComponent();
	if (!PreviewComponent || !PreviewComponent->IsPlaying())
	{
		return nullptr;
	}

	USoundBase* Sound = PreviewComponent->Sound;
	if (const USoundNode* Node = GetPreviewedNode(*PreviewComponent))
	{
		Sound = Node->GetTypedOuter<USoundCue>();
	}
	return Sound && CanReadAsset(Sound) ? Sound : nullptr;
}

USoundNode* UAudioPreviewSubsystem::GetPreviewSoundCueNode() const
{
	using namespace UE::Audio::AudioPreviewSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	const UAudioComponent* PreviewComponent = GetPreviewComponent();
	if (!PreviewComponent || !PreviewComponent->IsPlaying())
	{
		return nullptr;
	}

	USoundNode* Node = GetPreviewedNode(*PreviewComponent);
	return Node && CanReadAsset(Node) ? Node : nullptr;
}

UAsyncFunctionResultVoid* UAudioPreviewSubsystem::WaitForPreviewToFinishAsync(double TimeoutSeconds)
{
	using namespace UE::Audio::AudioPreviewSubsystem::Private;

	if (!FMath::IsFinite(TimeoutSeconds) || TimeoutSeconds <= 0.0)
	{
		return UE::AsyncFunctionResult::MakeErrorResult<UAsyncFunctionResultVoid>(FString::Printf(TEXT("WaitForPreviewToFinishAsync: TimeoutSeconds must be positive, got %g"), TimeoutSeconds));
	}

	UAsyncFunctionResultVoid* Result = NewObject<UAsyncFunctionResultVoid>();
	UAudioComponent* PreviewComponent = GetPreviewComponent();
	if (!PreviewComponent || !PreviewComponent->IsPlaying())
	{
		Result->SetCompleted();
		return Result;
	}

	PendingWaits.Add({ Result, PreviewComponent, FPlatformTime::Seconds() + TimeoutSeconds });
	if (!WaitTickerHandle.IsValid())
	{
		WaitTickerHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UAudioPreviewSubsystem::TickPendingWaits));
	}
	return Result;
}

void UAudioPreviewSubsystem::SetPreviewFloatParameter(FName ParameterName, float Value)
{
	if (UAudioComponent* PreviewComponent = GetPreviewComponentAcceptingParameter(TEXT("SetPreviewFloatParameter"), FAudioParameter(ParameterName, Value), TEXT("float")))
	{
		PreviewComponent->SetFloatParameter(ParameterName, Value);
	}
}

void UAudioPreviewSubsystem::SetPreviewIntParameter(FName ParameterName, int32 Value)
{
	if (UAudioComponent* PreviewComponent = GetPreviewComponentAcceptingParameter(TEXT("SetPreviewIntParameter"), FAudioParameter(ParameterName, Value), TEXT("int")))
	{
		PreviewComponent->SetIntParameter(ParameterName, Value);
	}
}

void UAudioPreviewSubsystem::SetPreviewBoolParameter(FName ParameterName, bool bValue)
{
	if (UAudioComponent* PreviewComponent = GetPreviewComponentAcceptingParameter(TEXT("SetPreviewBoolParameter"), FAudioParameter(ParameterName, bValue), TEXT("bool")))
	{
		PreviewComponent->SetBoolParameter(ParameterName, bValue);
	}
}

void UAudioPreviewSubsystem::SetPreviewTriggerParameter(FName ParameterName)
{
	if (UAudioComponent* PreviewComponent = GetPreviewComponentAcceptingParameter(TEXT("SetPreviewTriggerParameter"), FAudioParameter(ParameterName, EAudioParameterType::Trigger), TEXT("trigger")))
	{
		PreviewComponent->SetTriggerParameter(ParameterName);
	}
}

void UAudioPreviewSubsystem::SetPreviewVolumeMultiplier(float VolumeMultiplier)
{
	using namespace UE::Audio::AudioPreviewSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	if (!FMath::IsFinite(VolumeMultiplier) || VolumeMultiplier < 0.0f)
	{
		RaiseError(TEXT("SetPreviewVolumeMultiplier"), FString::Printf(TEXT("VolumeMultiplier must be zero or more, got %g"), VolumeMultiplier));
		return;
	}

	if (UAudioComponent* PreviewComponent = GetPlayingPreviewComponent(TEXT("SetPreviewVolumeMultiplier")))
	{
		PreviewComponent->SetVolumeMultiplier(VolumeMultiplier);
	}
}

void UAudioPreviewSubsystem::SetPreviewPitchMultiplier(float PitchMultiplier)
{
	using namespace UE::Audio::AudioPreviewSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	if (!FMath::IsFinite(PitchMultiplier) || PitchMultiplier <= 0.0f)
	{
		RaiseError(TEXT("SetPreviewPitchMultiplier"), FString::Printf(TEXT("PitchMultiplier must be positive, got %g"), PitchMultiplier));
		return;
	}

	if (UAudioComponent* PreviewComponent = GetPlayingPreviewComponent(TEXT("SetPreviewPitchMultiplier")))
	{
		PreviewComponent->SetPitchMultiplier(PitchMultiplier);
	}
}

void UAudioPreviewSubsystem::SetPreviewPaused(bool bPaused)
{
	using namespace UE::Audio::AudioPreviewSubsystem::Private;

	if (UAudioComponent* PreviewComponent = GetPlayingPreviewComponent(TEXT("SetPreviewPaused")))
	{
		PreviewComponent->SetPaused(bPaused);
	}
}

bool UAudioPreviewSubsystem::IsPreviewPaused() const
{
	using namespace UE::Audio::AudioPreviewSubsystem::Private;

	const UAudioComponent* PreviewComponent = GetPreviewComponent();
	return PreviewComponent && PreviewComponent->GetPlayState() == EAudioComponentPlayState::Paused;
}

void UAudioPreviewSubsystem::StartPreview(const TCHAR* FunctionName, USoundBase* Sound, USoundNode* Node, float StartTime, const FString& PreviewDescription)
{
	using namespace UE::Audio::AudioPreviewSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	if (!CheckStartTime(FunctionName, Sound, StartTime, PreviewDescription) || !ValidatePreviewAvailable(FunctionName))
	{
		return;
	}

	// Mirrors UEditorEngine::PlayPreviewSound, which has no start time.
	UAudioComponent* PreviewComponent = GEditor->ResetPreviewAudioComponent(Sound, Node);
	if (!PreviewComponent)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("failed to start a preview of %s"), *PreviewDescription));
		return;
	}
	PreviewComponent->Play(StartTime);
	GEditor->OnSoundBasePreview.Broadcast(Sound);
}

UAudioComponent* UAudioPreviewSubsystem::GetPreviewComponentAcceptingParameter(const TCHAR* FunctionName, const FAudioParameter& Parameter, const TCHAR* ParameterTypeName) const
{
	using namespace UE::Audio::AudioPreviewSubsystem::Private;
	using namespace UE::Audio::EditorScripting;

	if (Parameter.ParamName.IsNone())
	{
		RaiseError(FunctionName, TEXT("ParameterName must not be empty"));
		return nullptr;
	}

	UAudioComponent* PreviewComponent = GetPreviewComponent();
	if (!PreviewComponent || !PreviewComponent->IsPlaying() || !PreviewComponent->Sound)
	{
		RaiseError(FunctionName, TEXT("nothing is previewing; call PreviewSound first"));
		return nullptr;
	}

	if (!CheckSoundAcceptsParameter(FunctionName, *PreviewComponent->Sound, Parameter, ParameterTypeName))
	{
		return nullptr;
	}
	return PreviewComponent;
}

bool UAudioPreviewSubsystem::ValidatePreviewAvailable(const TCHAR* FunctionName) const
{
	using namespace UE::Audio::EditorScripting;

	if (!IsPreviewAvailable())
	{
		RaiseError(FunctionName, TEXT("editor audio is unavailable (audio disabled, e.g. -nosound, or no audio device)"));
		return false;
	}
	return true;
}

bool UAudioPreviewSubsystem::TickPendingWaits(float DeltaTime)
{
	using namespace UE::Audio::AudioPreviewSubsystem::Private;

	const UAudioComponent* CurrentComponent = GetPreviewComponent();
	const double Now = FPlatformTime::Seconds();

	// Completing a result runs script callbacks, which may start new waits, so complete them after the sweep.
	TArray<TPair<TObjectPtr<UAsyncFunctionResultVoid>, FString>> Finished;
	for (int32 Index = PendingWaits.Num() - 1; Index >= 0; --Index)
	{
		const FAudioPreviewWait& Wait = PendingWaits[Index];
		const UAudioComponent* WaitComponent = Wait.PreviewComponent.Get();
		if (!Wait.Result || Wait.Result->bIsComplete)
		{
			PendingWaits.RemoveAt(Index);
		}
		else if (Wait.Result->IsCanceled())
		{
			Finished.Emplace(Wait.Result, TEXT("WaitForPreviewToFinishAsync: canceled"));
			PendingWaits.RemoveAt(Index);
		}
		else if (!WaitComponent || WaitComponent != CurrentComponent || !WaitComponent->IsPlaying())
		{
			Finished.Emplace(Wait.Result, FString());
			PendingWaits.RemoveAt(Index);
		}
		else if (Now >= Wait.Deadline)
		{
			Finished.Emplace(Wait.Result, TEXT("WaitForPreviewToFinishAsync: the preview was still playing when the timeout elapsed"));
			PendingWaits.RemoveAt(Index);
		}
	}

	for (const TPair<TObjectPtr<UAsyncFunctionResultVoid>, FString>& Wait : Finished)
	{
		if (Wait.Value.IsEmpty())
		{
			Wait.Key->SetCompleted();
		}
		else
		{
			Wait.Key->SetError(Wait.Value);
		}
	}

	if (PendingWaits.IsEmpty())
	{
		WaitTickerHandle.Reset();
		return false;
	}
	return true;
}

void UAudioPreviewSubsystem::PreviewSoundWaveLoopRegion(const USoundWave* SoundWave, const double LoopStartTime, const double LoopEndTime)
{
	using namespace UE::Audio::EditorScripting;

	const TCHAR* FunctionName = TEXT("PreviewSoundWaveLoopRegion");
	if (!SoundWave)
	{
		RaiseError(FunctionName, TEXT("SoundWave must not be null"));
		return;
	}

	if (!CheckCanReadAsset(FunctionName, SoundWave) || !ValidatePreviewAvailable(FunctionName))
	{
		return;
	}

	TArray<uint8> PCMData;
	uint32 SampleRate = 0;
	uint16 NumChannels = 0;
	if (!SoundWave->GetImportedSoundWaveData(PCMData, SampleRate, NumChannels) || SampleRate == 0 || NumChannels == 0)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("'%s' has no imported audio"), *ToDisplayPath(SoundWave)));
		return;
	}

	const int32 NumFrames = PCMData.Num() / (sizeof(int16) * NumChannels);
	const double ImportedDuration = static_cast<double>(NumFrames) / SampleRate;
	if (!FMath::IsFinite(LoopStartTime) || !FMath::IsFinite(LoopEndTime) || LoopStartTime < 0.0 || LoopStartTime >= LoopEndTime || LoopEndTime > ImportedDuration)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("the loop region must lie within the %g seconds of '%s' with LoopStartTime before LoopEndTime, got %g to %g"),
			ImportedDuration, *ToDisplayPath(SoundWave), LoopStartTime, LoopEndTime));
		return;
	}

	const int32 StartFrame = FMath::RoundToInt32(LoopStartTime * SampleRate);
	const int32 EndFrame = FMath::Min(FMath::RoundToInt32(LoopEndTime * SampleRate), NumFrames);
	if (EndFrame <= StartFrame)
	{
		RaiseError(FunctionName, FString::Printf(TEXT("the loop region %g to %g is shorter than one frame"), LoopStartTime, LoopEndTime));
		return;
	}

	TArray<int16> LoopSamples;
	LoopSamples.Append(reinterpret_cast<const int16*>(PCMData.GetData()) + StartFrame * NumChannels, (EndFrame - StartFrame) * NumChannels);

	UAudioPreviewLoopWave* LoopWave = NewObject<UAudioPreviewLoopWave>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UAudioPreviewLoopWave::StaticClass(), *(SoundWave->GetName() + TEXT("_LoopRegion"))));
	LoopWave->SetLoop(MoveTemp(LoopSamples), NumChannels, SampleRate);
	LoopWave->Volume = SoundWave->Volume;
	LoopWave->Pitch = SoundWave->Pitch;
	LoopWave->SoundClassObject = SoundWave->SoundClassObject;
	LoopWave->bIsAmbisonics = SoundWave->bIsAmbisonics;

	StartPreview(FunctionName, LoopWave, nullptr, 0.0f, FString::Printf(TEXT("%g to %g seconds of '%s'"), LoopStartTime, LoopEndTime, *ToDisplayPath(SoundWave)));
}
