// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "SoundCueTemplateSettings.h"
#include "Templates/SubclassOf.h"

#include "SoundCueTemplateEditorSubsystem.generated.h"

#define UE_API SOUNDCUETEMPLATESEDITOR_API

class USoundCueTemplate;

/** Scriptable Sound Cue Template creation. Set a template's properties with set_editor_property; the template rebuilds its graph on each change. */
UCLASS(MinimalAPI)
class USoundCueTemplateEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/** Returns every Sound Cue Template class that can be created, as offered by the Content Browser. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCueTemplate")
	UE_API TArray<UClass*> GetSoundCueTemplateClasses();

	/** Creates a Sound Cue Template of TemplateClass at PackagePath/AssetName, the same way the Content Browser does. PackagePath may be a virtual path. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCueTemplate")
	UE_API USoundCueTemplate* CreateSoundCueTemplate(const FString& PackagePath, const FString& AssetName, TSubclassOf<USoundCueTemplate> TemplateClass);

	/** Returns the Sound Cue Template variation limits for each audio quality level, as Project Settings > Sound Cue Templates shows them. */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCueTemplate")
	UE_API TArray<FSoundCueTemplateQualitySettings> GetTemplateQualitySettings() const;

	/**
	 * Sets how many variations a Sound Cue Container keeps at audio quality level QualityLevel, per container type, and
	 * rebuilds the loaded Containers. Edits live in memory until SaveTemplateQualitySettings. Raises if QualityLevel is out
	 * of range or a limit is below 1 or above 32, the most children a sound node holds.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCueTemplate")
	UE_API void SetTemplateQualitySettings(int32 QualityLevel, int32 MaxConcatenatedVariations, int32 MaxRandomizedVariations, int32 MaxMixVariations);

	/**
	 * Saves the Sound Cue Template project settings to the project's DefaultGame.ini, checking it out first. Raises if the
	 * file can't be written, or where the editor hides Project Settings (as UEFN does).
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|SoundCueTemplate")
	UE_API void SaveTemplateQualitySettings();
};

#undef UE_API
