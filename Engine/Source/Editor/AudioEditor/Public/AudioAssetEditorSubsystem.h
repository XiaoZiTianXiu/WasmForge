// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"
#include "Math/Transform.h"
#include "Math/Vector.h"
#include "Sound/SoundAttenuation.h"
#include "UObject/NameTypes.h"

#include "AudioAssetEditorSubsystem.generated.h"

#define UE_API AUDIOEDITOR_API

class UEndpointSubmix;
class USoundBase;
class USoundSubmixBase;
class USoundWave;

/** The comment bubble on a Submix's node in the Submix graph editor. */
USTRUCT(meta = (PythonType))
struct FAudioSubmixComment
{
	GENERATED_BODY()

	UPROPERTY(meta = (PythonReadOnly))
	FString Text;

	/** Whether the bubble shows. Hiding it keeps the text. */
	UPROPERTY(meta = (PythonReadOnly))
	bool bVisible = false;
};

/**
 * Scriptable editing of mix routing assets and audio project settings, and queries of how sounds attenuate. Edits apply the
 * same rules as their own editors.
 */
UCLASS(MinimalAPI)
class UAudioAssetEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/**
	 * Routes Submix into NewParent, removing it from its previous parent. Pass None to disconnect it.
	 * Raises wherever the Submix editor would refuse the same connection: Submix is an endpoint or dynamic,
	 * the link would form a loop, or the two soundfield formats are incompatible.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Submix")
	UE_API void SetSubmixParent(USoundSubmixBase* Submix, USoundSubmixBase* NewParent);

	/**
	 * Returns the endpoint types an Endpoint Submix can send to, as the Submix details panel lists them. A type whose
	 * endpoint isn't implemented on this platform is still listed; a submix set to it sends nothing.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Submix")
	UE_API TArray<FName> GetAvailableEndpointTypes() const;

	/**
	 * Sets the endpoint type Submix sends to. Names match case-insensitively.
	 * Raises if EndpointType isn't one of GetAvailableEndpointTypes().
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Submix")
	UE_API void SetSubmixEndpointType(UEndpointSubmix* Submix, FName EndpointType);

	/** Returns the comment bubble on Submix's node in the Submix graph editor. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Submix")
	UE_API FAudioSubmixComment GetSubmixComment(USoundSubmixBase* Submix) const;

	/**
	 * Sets the comment bubble on Submix's node in the Submix graph editor and whether it shows, updating an open editor.
	 * Empty text removes the comment and hides the bubble.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Submix")
	UE_API void SetSubmixComment(USoundSubmixBase* Submix, const FString& Text, bool bVisible = true);

	/**
	 * Saves the audio project settings (unreal.AudioSettings) to the project's DefaultEngine.ini, checking it out first.
	 * Edits made from script live only in memory until this is called. Raises if the file can't be written, or where the
	 * editor hides Project Settings (as UEFN does).
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Settings")
	UE_API void SaveAudioSettings();

	/**
	 * Reimports SoundWave from its source file, keeping its settings, as the editor's Reimport does. Pass SourceFile to
	 * reimport from a different file, which becomes the new source. Raises if the file is missing or the import fails.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Wave")
	UE_API void ReimportSoundWave(USoundWave* SoundWave, const FString& SourceFile = TEXT(""));

	/**
	 * Imports SourceFile as a new, unsaved Sound Wave named AssetName in PackagePath. Pass TemplateSoundWave to copy its
	 * properties, as importing with a Sound Wave selected as the template does; without one, the Content Browser selection
	 * is ignored. Raises if an asset already exists there, the folder isn't writable, the file is missing, or the import fails.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Sound Wave")
	UE_API USoundWave* ImportSoundWave(
		const FString& SourceFile,
		const FString& PackagePath,
		const FString& AssetName,
		USoundWave* TemplateSoundWave = nullptr);

	/**
	 * Returns the linear gain, from 0 to 1, that Settings' distance attenuation gives a sound placed at SourceTransform and heard
	 * at ListenerLocation. The transform's rotation orients box, capsule and cone shapes. Only volume attenuation by distance and
	 * shape is included: not listener focus, occlusion, priority attenuation or the air absorption filters. Returns 1 when
	 * Settings doesn't attenuate (bAttenuate is off).
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Attenuation")
	UE_API float GetAttenuationGainAtLocation(const FSoundAttenuationSettings& Settings, const FTransform& SourceTransform, const FVector& ListenerLocation) const;

	/**
	 * Returns how far from the sound, in cm, Settings' distance attenuation lets it be heard, as the engine measures it for
	 * max_distance: the largest shape extent plus the falloff distance. That's exact for spheres and capsules. A box can
	 * still be heard past it, out to its corners plus the falloff, and a cone's ConeOffset and cone sphere aren't included.
	 * Returns the audio engine's maximum world distance when Settings doesn't attenuate, or attenuates to a level that
	 * never reaches silence.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Attenuation")
	UE_API float GetAttenuationMaxDistance(const FSoundAttenuationSettings& Settings) const;

	/**
	 * GetAttenuationGainAtLocation for the attenuation Sound plays with: its Sound Attenuation asset or override. For a Sound
	 * Cue, the gain of its loudest path, as playback multiplies it: the cue's own attenuation times every Attenuation node
	 * between the output and a wave player or Wave Param node, so a path that passes no Attenuation node keeps the cue's
	 * own gain. Branches that reach neither don't count, and a cue with nothing to play returns its own gain. Only
	 * Attenuation nodes count; volume changes from other nodes, Distance Crossfade included, don't. A component's
	 * attenuation override isn't included, because it replaces the settings of the sound and of every node. Returns 1 when
	 * Sound has no attenuation. Raises if any attenuation in Sound can't be evaluated, including on branches that don't
	 * count.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Attenuation")
	UE_API float GetSoundAttenuationGainAtLocation(const USoundBase* Sound, const FTransform& SourceTransform, const FVector& ListenerLocation) const;

	/**
	 * Returns how far away, in cm, Sound can be heard, computed from its current attenuation the way playback does. The
	 * max_distance property is only updated when the sound itself loads or is edited, so it can be out of date after a Sound
	 * Attenuation asset it uses changes. Returns the audio engine's maximum world distance when Sound has no attenuation.
	 * A Sound Cue Attenuation node with bAttenuate off still counts its shape and falloff here, and playback culls short
	 * one-shots of the cue beyond that distance even though the node doesn't lower their volume. Each shape is measured as
	 * in GetAttenuationMaxDistance, except that when culling, playback widens the range of a sound's own box attenuation
	 * (not a cue node's) by a factor of sqrt(2).
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Attenuation")
	UE_API float GetSoundMaxDistance(const USoundBase* Sound) const;
};

#undef UE_API
