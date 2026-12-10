// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "EditorSubsystem.h"
#include "Sound/ReverbSettings.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundSourceBusSend.h"
#include "Sound/SoundSubmix.h"
#include "Sound/SoundSubmixSend.h"
#include "UObject/ObjectPtr.h"

#include "AudioRuntimeStateSubsystem.generated.h"

#define UE_API AUDIOEDITOR_API

class AAudioVolume;
class UAudioBus;
class UAudioComponent;
class USoundEffectSubmixPreset;
class USoundCue;
class USoundMix;
class USoundSubmix;
class USoundSubmixBase;
class USoundWave;

// A Reverb Effect activated through GameplayStatics.activate_reverb_effect.
USTRUCT(meta = (PythonType))
struct FAudioActivatedReverb
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FName Tag;

	UPROPERTY(meta = (PythonReadOnly))
	float Priority = 0.0f;

	UPROPERTY(meta = (PythonReadOnly))
	FReverbSettings ReverbSettings;
};

USTRUCT(meta = (PythonType))
struct FAudioVolumeReverb
{
	GENERATED_BODY()

	// None when no enabled Audio Volume holds a listener; ReverbSettings are then the world's defaults. ReverbSettings are
	// the volume's own, so with bApplyReverb off the device plays the world's default reverb instead.
	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<AAudioVolume> AudioVolume;

	UPROPERTY(meta = (PythonReadOnly))
	float Priority = 0.0f;

	UPROPERTY(meta = (PythonReadOnly))
	FReverbSettings ReverbSettings;
};

USTRUCT(meta = (PythonType))
struct FAudioActiveSoundMix
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<USoundMix> SoundMix;

	UPROPERTY(meta = (PythonReadOnly))
	bool bIsBaseSoundMix = false;

	UPROPERTY(meta = (PythonReadOnly))
	int32 PushCount = 0;

	// Pushes from passive Sound Mix modifiers on playing Sound Classes.
	UPROPERTY(meta = (PythonReadOnly))
	int32 PassivePushCount = 0;

	// How much of the mix is applied: 0 during its initial delay, rising to 1 over its fade-in and falling back over its fade-out.
	UPROPERTY(meta = (PythonReadOnly))
	float FadeAmount = 0.0f;

	// Whether this is the device's current EQ mix, of which there is at most one. A newly pushed mix takes over if its EQ
	// Priority is higher, and a mix gives it up once it starts fading out. One with Apply EQ off can still be it, and applies flat
	// EQ. The EQ is only heard through the legacy EQ submix, which au.DisableSubmixEffectEQ 1 (the default) turns off, and only
	// on Sound Classes with Apply Effects.
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsCurrentEQMix = false;
};

// A Sound Class override set with GameplayStatics.set_sound_mix_class_override. Read it to inspect or migrate a legacy
// Sound Mix setup; new mixing should use AudioModulation.
USTRUCT(meta = (PythonType))
struct FAudioSoundMixClassOverride
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	TObjectPtr<USoundClass> SoundClass;

	// The adjusters the override fades to. While it clears, the mix's own adjusters for the class, or 1 if it has none.
	UPROPERTY(meta = (PythonReadOnly))
	float VolumeAdjuster = 1.0f;

	UPROPERTY(meta = (PythonReadOnly))
	float PitchAdjuster = 1.0f;

	UPROPERTY(meta = (PythonReadOnly))
	bool bApplyToChildren = false;

	// The fade time of the last set or clear.
	UPROPERTY(meta = (PythonReadOnly))
	float FadeTime = 0.0f;

	// True while the audio device applies the override: from the first device update after the mix is pushed until the
	// popped mix has finished fading out.
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsApplied = false;

	// The adjusters in effect now, moving towards VolumeAdjuster and PitchAdjuster over FadeTime. 1 while not applied.
	UPROPERTY(meta = (PythonReadOnly))
	float CurrentVolume = 1.0f;

	UPROPERTY(meta = (PythonReadOnly))
	float CurrentPitch = 1.0f;

	// True while GameplayStatics.clear_sound_mix_class_override fades it out. It's removed when the fade ends, which only
	// happens while the mix is pushed.
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsClearing = false;
};

USTRUCT(meta = (PythonType))
struct FAudioSubmixEffectChain
{
	GENERATED_BODY()

	// The chain playing on the submix, or fading in after a change. Removed effects and presets the user can't open are
	// left out, so indices here don't match the indices AudioMixerLibrary's effect functions take.
	UPROPERTY(meta = (PythonReadOnly))
	TArray<TObjectPtr<USoundEffectSubmixPreset>> EffectChain;

	// True while a chain from AudioMixerLibrary.set_submix_effect_chain_override replaces the submix's own.
	UPROPERTY(meta = (PythonReadOnly))
	bool bIsOverrideActive = false;
};

// A scale set with a fade time, such as GameplayStatics.set_global_pitch_modulation's.
USTRUCT(meta = (PythonType))
struct FAudioFadingScale
{
	GENERATED_BODY()

	// The scale playback uses now. Moves towards TargetValue as the audio device updates.
	UPROPERTY(meta = (PythonReadOnly))
	float Value = 1.0f;

	UPROPERTY(meta = (PythonReadOnly))
	float TargetValue = 1.0f;
};

// The scales GameplayStatics.set_global_listener_focus_parameters sets, after it clamps them to zero or more.
USTRUCT(meta = (PythonType))
struct FAudioListenerFocusScales
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	float FocusAzimuthScale = 1.0f;

	UPROPERTY(meta = (PythonReadOnly))
	float NonFocusAzimuthScale = 1.0f;

	UPROPERTY(meta = (PythonReadOnly))
	float FocusDistanceScale = 1.0f;

	UPROPERTY(meta = (PythonReadOnly))
	float NonFocusDistanceScale = 1.0f;

	UPROPERTY(meta = (PythonReadOnly))
	float FocusVolumeScale = 1.0f;

	UPROPERTY(meta = (PythonReadOnly))
	float NonFocusVolumeScale = 1.0f;

	UPROPERTY(meta = (PythonReadOnly))
	float FocusPriorityScale = 1.0f;

	UPROPERTY(meta = (PythonReadOnly))
	float NonFocusPriorityScale = 1.0f;
};

// An Audio Component's bus sends and output-to-bus-only override, as GetAudioComponentBusRouting reports them.
USTRUCT(meta = (PythonType))
struct FAudioComponentBusRouting
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FSoundSourceBusSendInfo> PreEffectBusSends;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FSoundSourceBusSendInfo> PostEffectBusSends;

	UPROPERTY(meta = (PythonReadOnly))
	TArray<FSoundSourceBusSendInfo> PostAttenuationBusSends;

	// Whether AudioComponent.set_output_to_bus_only overrides the sound's own routing.
	UPROPERTY(meta = (PythonReadOnly))
	bool bOutputToBusOnlyOverridden = false;

	// The override's value, false when not overridden. True turns off the sound's base submix output and Submix Sends; false
	// forces them on. Attenuation submix sends and reverb or spatialization plugin sends still play either way, HRTF with an
	// external send never uses the base submix, and editor preview sounds ignore the override.
	UPROPERTY(meta = (PythonReadOnly))
	bool bOutputToBusOnly = false;

	// Whether a set_output_to_bus_only(True) has forced the bus sends on whatever the sound's Enable Bus Sends says. A later
	// False doesn't undo it.
	UPROPERTY(meta = (PythonReadOnly))
	bool bBusSendsForcedOn = false;
};

USTRUCT(meta = (PythonType))
struct FAudioSubmixAnalysisState
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	bool bIsEnvelopeFollowing = false;

	UPROPERTY(meta = (PythonReadOnly))
	bool bIsSpectrumAnalyzing = false;

	// The rest are the settings the analysis is running with, and are left at their defaults while it isn't.
	UPROPERTY(meta = (PythonReadOnly))
	EFFTSize FFTSize = EFFTSize::DefaultSize;

	UPROPERTY(meta = (PythonReadOnly))
	EFFTPeakInterpolationMethod InterpolationMethod = EFFTPeakInterpolationMethod::Linear;

	UPROPERTY(meta = (PythonReadOnly))
	EFFTWindowType WindowType = EFFTWindowType::Hann;

	UPROPERTY(meta = (PythonReadOnly))
	float HopSize = 0.0f;

	UPROPERTY(meta = (PythonReadOnly))
	EAudioSpectrumType SpectrumType = EAudioSpectrumType::MagnitudeSpectrum;
};

// The linear gains SoundSubmix.set_submix_output_volume, set_submix_wet_level and set_submix_dry_level apply. They multiply
// with the submix's own Output, Wet and Dry Levels and any modulation, so they aren't its overall levels.
USTRUCT(meta = (PythonType))
struct FAudioSubmixLevels
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	float OutputVolume = 1.0f;

	UPROPERTY(meta = (PythonReadOnly))
	float WetLevel = 1.0f;

	UPROPERTY(meta = (PythonReadOnly))
	float DryLevel = 1.0f;
};

// Read-back of what the running audio engine is doing, for scripts to verify their own changes, plus the editor's own
// realtime audio controls.
UCLASS(MinimalAPI)
class UAudioRuntimeStateSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	// Reverb Effects activated by tag on the audio device of WorldContextObject's world, highest priority first. The device
	// applies the first unless the listener's Audio Volume applies reverb at equal or higher priority. Effects the user can't
	// open are None.
	// Raises like GetActiveSoundMixes.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Reverb")
	UE_API TArray<FAudioActivatedReverb> GetActivatedReverbEffects(const UObject* WorldContextObject) const;

	// The highest priority enabled Audio Volume holding a listener in WorldContextObject's world, and its reverb. A Reverb
	// Effect the user can't open is None. Raises like GetActiveSoundMixes, and if the world has no listener.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Reverb")
	UE_API FAudioVolumeReverb GetListenerAudioVolumeReverb(const UObject* WorldContextObject) const;

	// Sound Mixes applied on the audio device of WorldContextObject's world, including the base mix. A pushed mix is listed
	// straight away; FadeAmount updates as the editor ticks. Editor only: raises if audio has its own thread, or if the world
	// doesn't play audio.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Mix")
	UE_API TArray<FAudioActiveSoundMix> GetActiveSoundMixes(const UObject* WorldContextObject) const;

	// For inspecting legacy Sound Mix setups, such as when migrating them to AudioModulation; new mixing should use
	// AudioModulation's Control Buses and Control Bus Mixes instead of Sound Mixes.
	// The override GameplayStatics.set_sound_mix_class_override set for SoundClass in SoundMix on the audio device of
	// WorldContextObject's world. SoundClass is None in the result if there's none. Overrides are kept until cleared, whether
	// or not the mix is pushed, and fades only move as the editor ticks. There's no listing of every overridden class: the
	// device keys overrides by raw pointer without keeping their classes alive, so only a class the caller holds is safe to
	// look up. Raises like GetActiveSoundMixes, and if SoundMix or SoundClass is None or can't be opened.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Mix")
	UE_API FAudioSoundMixClassOverride GetSoundMixClassOverride(
		const UObject* WorldContextObject,
		USoundMix* SoundMix,
		USoundClass* SoundClass) const;

	// SoundClass's properties as playback uses them, with its parent classes and every applied Sound Mix folded in. Updated
	// as the editor ticks, so a mix pushed in the same script isn't reflected yet. Raises like GetActiveSoundMixes, and if
	// SoundClass hasn't been loaded or edited since it was created, so the audio device doesn't know it.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Class")
	UE_API FSoundClassProperties GetSoundClassCurrentProperties(const UObject* WorldContextObject, USoundClass* SoundClass) const;

	// Solos SoundClass like the Sound Class editor's Solo button: while any Sound Class is soloed, sounds in other classes
	// are muted. Classes are matched by name, so classes whose names contain SoundClass's name are affected too. Applies to
	// every audio device until cleared or until PIE starts or stops. Raises if SoundClass is None or not accessible, or if
	// audio is disabled.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Class")
	UE_API void SetSoundClassSolo(USoundClass* SoundClass, bool bSolo);

	// Mutes SoundClass like the Sound Class editor's Mute button, matched by name as SetSoundClassSolo is. Raises like
	// SetSoundClassSolo.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Class")
	UE_API void SetSoundClassMute(USoundClass* SoundClass, bool bMute);

	// True only if SoundClass itself was soloed, from script, the editor or the console. Raises like SetSoundClassSolo.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Class")
	UE_API bool IsSoundClassSoloed(USoundClass* SoundClass) const;

	// True only if SoundClass itself was muted, not if it's silent because another class is soloed or a name matched.
	// Raises like SetSoundClassSolo.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Class")
	UE_API bool IsSoundClassMuted(USoundClass* SoundClass) const;

	// Solos Submix like au.submix.solo: the submixes it routes from and to are soloed too, so while any submix is soloed,
	// only those chains are heard. Applies until cleared or until PIE starts or stops. Raises if Submix is None, not
	// accessible or an endpoint submix, which has no chain to solo, or if audio is disabled.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Submix")
	UE_API void SetSubmixSolo(USoundSubmixBase* Submix, bool bSolo);

	// Mutes Submix like au.submix.mute. Raises if Submix is None or not accessible, or if audio is disabled.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Submix")
	UE_API void SetSubmixMute(USoundSubmixBase* Submix, bool bMute);

	// True only for a submix soloed directly, not one soloed as part of another submix's chain. Raises like SetSubmixMute.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Submix")
	UE_API bool IsSubmixSoloed(USoundSubmixBase* Submix) const;

	// True only for a submix muted directly, not one silent because another submix is soloed. Raises like SetSubmixMute.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Submix")
	UE_API bool IsSubmixMuted(USoundSubmixBase* Submix) const;

	// Solos SoundWave like the content browser's Solo entry: while any Sound Wave is soloed, other waves are muted. Waves are
	// matched by name, so waves whose names contain SoundWave's name are affected too. Applies to every audio device until
	// cleared or until PIE starts or stops. Raises if SoundWave is None or not accessible, or if audio is disabled.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Wave")
	UE_API void SetSoundWaveSolo(USoundWave* SoundWave, bool bSolo);

	// Mutes SoundWave like the content browser's Mute entry, matched by name as SetSoundWaveSolo is. Raises like
	// SetSoundWaveSolo.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Wave")
	UE_API void SetSoundWaveMute(USoundWave* SoundWave, bool bMute);

	// True only if SoundWave itself was soloed, not if another solo's name matched it. Raises like SetSoundWaveSolo.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Wave")
	UE_API bool IsSoundWaveSoloed(USoundWave* SoundWave) const;

	// True only if SoundWave itself was muted, not if it's silent because of a solo or a name match. Raises like
	// SetSoundWaveSolo.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Wave")
	UE_API bool IsSoundWaveMuted(USoundWave* SoundWave) const;

	// Solos SoundCue as SetSoundWaveSolo does a wave. Playback matches the root sound of whatever is playing, so while any
	// Sound Cue is soloed, every sound not started from a matching cue is muted, including waves and MetaSounds played
	// directly. Raises like SetSoundWaveSolo.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Cue")
	UE_API void SetSoundCueSolo(USoundCue* SoundCue, bool bSolo);

	// Mutes the sounds SoundCue plays, matched by name as SetSoundWaveSolo is. Raises like SetSoundWaveSolo.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Cue")
	UE_API void SetSoundCueMute(USoundCue* SoundCue, bool bMute);

	// True only if SoundCue itself was soloed, not if another solo's name matched it. Raises like SetSoundWaveSolo.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Cue")
	UE_API bool IsSoundCueSoloed(USoundCue* SoundCue) const;

	// True only if SoundCue itself was muted, not if it's silent because of a solo or a name match. Raises like
	// SetSoundWaveSolo.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Cue")
	UE_API bool IsSoundCueMuted(USoundCue* SoundCue) const;

	// Clears every solo and mute, including Sound Wave and Sound Cue ones, like the Clear All Mutes/Solos menu entry. Raises
	// if audio is disabled.
	UFUNCTION(meta = (PythonCallable), Category = "Audio")
	UE_API void ClearSoloAndMute();

	// Submix's effect chain as the audio device of WorldContextObject's world runs it. Changes to the chain apply when the
	// device next renders: a few milliseconds later on a realtime device, but only as the editor ticks on a non-realtime or
	// deterministic one, so read back a change in a later tick rather than in the script that made it. Raises like
	// GetActiveSoundMixes, and if the audio device hasn't registered Submix.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Effects")
	UE_API FAudioSubmixEffectChain GetSubmixEffectChain(const UObject* WorldContextObject, USoundSubmix* Submix) const;

	// Audio Buses registered to Submix on the audio device of WorldContextObject's world through
	// AudioMixerLibrary.register_audio_bus_to_submix, in registration order. Lists what was registered: the device applies a
	// registration a few milliseconds later, and only registrations made since it created Submix's current instance are known.
	// Buses the user can't open are left out. Raises like GetSubmixEffectChain.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Submix")
	UE_API TArray<UAudioBus*> GetAudioBusesRegisteredToSubmix(const UObject* WorldContextObject, USoundSubmix* Submix) const;

	// The submix sends set up for AudioComponent: its sound's own, with AudioComponent.set_submix_send levels replacing a send
	// to the same submix or added after them. While it isn't playing, the sends its next play would start with. Whether they
	// apply is up to the sound's Enable Submix Sends and output-to-bus-only settings, and attenuation submix sends aren't
	// included. Sends to submixes the user can't open are left out, and with several sounds playing at once it reports one
	// of them. Raises like GetActiveSoundMixes, and off the game thread.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Submix")
	UE_API TArray<FSoundSubmixSendInfo> GetAudioComponentSubmixSends(const UAudioComponent* AudioComponent) const;

	// The pitch scale GameplayStatics.set_global_pitch_modulation applies to every sound. A fade only moves while the game
	// ticks, so outside PIE it stalls unless Real Time Audio is on. Raises like GetActiveSoundMixes.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Pitch")
	UE_API FAudioFadingScale GetGlobalPitchModulation(const UObject* WorldContextObject) const;

	// SoundClass's attenuation distance scale: its authored AttenuationDistanceScale until
	// GameplayStatics.set_sound_class_distance_scale changes it, and again once the class is edited. Sound Mixes don't affect it, so it's apart from
	// GetSoundClassCurrentProperties. Raises like GetSoundClassCurrentProperties.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Class")
	UE_API FAudioFadingScale GetSoundClassDistanceScale(const UObject* WorldContextObject, USoundClass* SoundClass) const;

	// The focus scales GameplayStatics.set_global_listener_focus_parameters applies on top of every attenuation's own.
	// Raises like GetActiveSoundMixes.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Attenuation")
	UE_API FAudioListenerFocusScales GetGlobalListenerFocusParameters(const UObject* WorldContextObject) const;

	// Whether the level editor's realtime audio is muted, as shown by the volume control in the viewport toolbar. While muted
	// and no Play In Editor session runs, the editor pauses game sounds such as placed ambient sounds, unless a viewport forces
	// realtime audio (a cinematic preview, say). UI sounds keep playing, and that includes previews and sounds GameplayStatics
	// spawns in the editor world.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Editor")
	UE_API bool IsRealTimeAudioMuted() const;

	// Mutes or unmutes the level editor's realtime audio the way the toolbar volume control does. The editor applies it on its
	// next tick, and saves it to the user's editor settings like the control does, so put the old value back when done.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Editor")
	UE_API void SetRealTimeAudioMuted(bool bMuted);

	// The level editor's realtime audio volume, 0 to 1. Unlike the toolbar control, it doesn't drop to 0 while muted.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Editor")
	UE_API float GetRealTimeAudioVolume() const;

	// Sets the level editor's realtime audio volume, 0 to 1, like the toolbar volume control, but without unmuting. It saves to
	// the user's editor settings like the control does, so put the old value back when done. The editor applies it as the app
	// volume on its next tick, but only with no Play In Editor session and while the editor has focus or Allow Background Audio
	// is on; unfocused, the app volume is 0 whatever this says. Previews, non-realtime audio devices and au.DisableAppVolume 1
	// ignore it. Raises outside 0 to 1.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Editor")
	UE_API void SetRealTimeAudioVolume(float Volume);

	// The bus sends set up for AudioComponent: its sound's own, with the AudioComponent.set_source_bus_send_* and
	// set_audio_bus_send_* levels replacing a send to the same bus or added after them, plus any set_output_to_bus_only
	// override. While it isn't playing, what its next play would start with, not counting sends added as the sound starts
	// (Audio Mutators, say). Whether the sends apply is up to the sound's Enable Bus Sends setting or bBusSendsForcedOn.
	// Sends to buses the user can't open are left out, and with several sounds playing at once it reports one of them.
	// Raises like GetActiveSoundMixes, off the game thread, and if it's playing but its sound hasn't reached the audio device.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Bus")
	UE_API FAudioComponentBusRouting GetAudioComponentBusRouting(const UAudioComponent* AudioComponent) const;

	// Whether Submix is envelope following and spectrum analysing on the audio device of WorldContextObject's world, and the
	// spectrum analysis settings. Envelope following counts every start until it's stopped as often, and Audio Insights starts
	// it on every submix to meter them. Spectrum analysis isn't counted: a second start replaces the settings, and any stop
	// ends it for every caller. Envelope attack and release times aren't included. Raises like GetSubmixEffectChain.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Analysis")
	UE_API FAudioSubmixAnalysisState GetSubmixAnalysisState(const UObject* WorldContextObject, USoundSubmix* Submix) const;

	// The gains last set on Submix through set_submix_output_volume, set_submix_wet_level and set_submix_dry_level for the
	// audio device of WorldContextObject's world, clamped to 0..1 as playback applies them; 1 for any not set since Submix was
	// last registered there. These are the requested gains: the device applies them a few milliseconds later. Gains set from
	// C++ straight through the audio device aren't seen. Raises like GetSubmixEffectChain.
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Submix")
	UE_API FAudioSubmixLevels GetSubmixLevels(const UObject* WorldContextObject, USoundSubmix* Submix) const;
};

#undef UE_API
