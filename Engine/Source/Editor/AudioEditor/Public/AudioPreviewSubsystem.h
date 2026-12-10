// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Ticker.h"
#include "EditorSubsystem.h"

#include "AudioPreviewSubsystem.generated.h"

#define UE_API AUDIOEDITOR_API

class UAsyncFunctionResultVoid;
class UAudioComponent;
class USoundBase;
class USoundCue;
class USoundNode;
class USoundWave;
struct FAudioParameter;

USTRUCT()
struct FAudioPreviewWait
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<UAsyncFunctionResultVoid> Result;

	TWeakObjectPtr<UAudioComponent> PreviewComponent;
	double Deadline = 0.0;
};

/** Scriptable editor audio preview, the route for auditioning sounds from a script. Sounds played into the editor world follow the application volume, which is zero while the editor is unfocused unless Allow Background Audio is on; the preview voice ignores it. Shares the editor's single preview voice, so scripted and Content Browser previews replace each other. Parameter names are checked against the playing sound, except for Sound Cues, which do not declare them. */
UCLASS(MinimalAPI)
class UAudioPreviewSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	UE_API virtual void Deinitialize() override;

	/** Returns true if the editor can play preview audio (false when audio is disabled, e.g. -nosound). */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API bool IsPreviewAvailable() const;

	/** Plays Sound on the editor preview voice from StartTime seconds, replacing any current preview. Raises if editor audio is unavailable or StartTime is negative or past the end of the sound. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API void PreviewSound(USoundBase* Sound, float StartTime = 0.0f);

	/** Plays a single node of a Sound Cue, and everything under it, on the editor preview voice from StartTime seconds. Raises if editor audio is unavailable or StartTime is negative. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API void PreviewSoundCueNode(USoundCue* SoundCue, USoundNode* Node, float StartTime = 0.0f);

	/** Stops every editor preview, paused ones included: the shared preview voice and asset editors' own playback, such as
	 * the Waveform Editor's. Synth-owned preview audio, such as the Media Player editor's, is left alone. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API void StopPreview();

	/** Returns true while the shared preview voice is playing, paused included, or while an asset editor's own playback,
	 * such as the Waveform Editor's, is playing and not paused. Synth-owned preview audio, such as the Media Player
	 * editor's, doesn't count. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API bool IsPreviewing() const;

	/** Returns the sound playing on the editor preview voice, whether a script, the Content Browser or an editor UI sound started it, or None when nothing is previewing. While one Sound Cue node previews, returns its Sound Cue. Also None when the sound is in a folder this editor hides. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API USoundBase* GetPreviewSound() const;

	/** Returns the Sound Cue node playing on the editor preview voice, or None when a whole sound, or nothing, is previewing, or when its Sound Cue is in a folder this editor hides. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API USoundNode* GetPreviewSoundCueNode() const;

	/**
	 * Completes when the shared preview voice, which the Preview functions play on, finishes, is stopped or is replaced; completes
	 * at once if it isn't playing. Asset editors' own playback, which IsPreviewing also reports, isn't waited on. Fails after
	 * TimeoutSeconds, which must be positive.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API UAsyncFunctionResultVoid* WaitForPreviewToFinishAsync(double TimeoutSeconds = 30.0);

	/** Sets a float parameter (for example a MetaSound input) on the playing preview. Raises if the playing sound has no such float parameter. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API void SetPreviewFloatParameter(FName ParameterName, float Value);

	/** Sets an int parameter on the playing preview. Raises if the playing sound has no such int parameter. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API void SetPreviewIntParameter(FName ParameterName, int32 Value);

	/** Sets a bool parameter on the playing preview. Raises if the playing sound has no such bool parameter. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API void SetPreviewBoolParameter(FName ParameterName, bool bValue);

	/** Fires a trigger parameter on the playing preview. Raises if the playing sound has no such trigger parameter. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API void SetPreviewTriggerParameter(FName ParameterName);

	/** Scales the playing preview's volume, where 1 is the sound's own volume and 0 mutes it. The next preview starts at 1 again. Raises if nothing is previewing or VolumeMultiplier is negative. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API void SetPreviewVolumeMultiplier(float VolumeMultiplier);

	/** Scales the playing preview's pitch, where 1 is the sound's own pitch. The audio engine clamps the result to the project's pitch range, 0.4 to 2 by default. The next preview starts at 1 again. Raises if nothing is previewing or PitchMultiplier is not positive. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API void SetPreviewPitchMultiplier(float PitchMultiplier);

	/** Pauses or resumes the playing preview. A paused preview still counts as previewing, so WaitForPreviewToFinishAsync keeps waiting, and its timeout keeps running. Raises if nothing is previewing. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API void SetPreviewPaused(bool bPaused);

	/** Returns true while the preview is paused. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API bool IsPreviewPaused() const;

	/**
	 * Loops the part of SoundWave from LoopStartTime to LoopEndTime seconds on the editor preview voice until stopped or
	 * replaced, without changing the asset. Times are in the imported audio and it plays as imported, so waveform transformations
	 * such as Normalize and fades don't apply and the level can differ from the Waveform Editor's loop preview. The preview
	 * keeps the wave's volume, pitch, sound class and ambisonics, but not its submix, effects or sends. Raises if editor audio is
	 * unavailable, SoundWave has no imported audio, or the region is empty or outside it.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Preview")
	UE_API void PreviewSoundWaveLoopRegion(const USoundWave* SoundWave, const double LoopStartTime, const double LoopEndTime);

private:
	void StartPreview(const TCHAR* FunctionName, USoundBase* Sound, USoundNode* Node, float StartTime, const FString& PreviewDescription);
	UAudioComponent* GetPreviewComponentAcceptingParameter(const TCHAR* FunctionName, const FAudioParameter& Parameter, const TCHAR* ParameterTypeName) const;
	bool ValidatePreviewAvailable(const TCHAR* FunctionName) const;
	bool TickPendingWaits(float DeltaTime);

	UPROPERTY(Transient)
	TArray<FAudioPreviewWait> PendingWaits;

	FTSTicker::FDelegateHandle WaitTickerHandle;
};

#undef UE_API
