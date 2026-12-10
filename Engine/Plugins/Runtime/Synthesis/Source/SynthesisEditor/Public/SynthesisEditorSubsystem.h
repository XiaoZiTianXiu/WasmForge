// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "EditorSubsystem.h"

#include "SynthesisEditorSubsystem.generated.h"

#define UE_API SYNTHESISEDITOR_API

class UAudioImpulseResponse;
class USoundWave;

/** Scriptable creation of Synthesis plugin assets. */
UCLASS(MinimalAPI)
class USynthesisEditorSubsystem : public UEditorSubsystem
{
	GENERATED_BODY()

public:
	/**
	 * Creates an Impulse Response at PackagePath/AssetName from SoundWave's imported audio, as the Sound Wave's
	 * Create Impulse Response action does. PackagePath may be a virtual path. Raises if SoundWave is procedural
	 * or has no imported audio.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Audio|Synthesis")
	UE_API UAudioImpulseResponse* CreateImpulseResponse(USoundWave* SoundWave, const FString& PackagePath, const FString& AssetName);
};

#undef UE_API
