// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/LevelSequenceEditorSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(LevelSequenceEditorSettings)

ULevelSequenceEditorSettings::ULevelSequenceEditorSettings(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bAutoBindToSimulate = true;
	bAutoBindToPIE      = true;
}

ULevelSequenceWithShotsSettings::ULevelSequenceWithShotsSettings(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, Name(TEXT("Sequence"))
	, Suffix(TEXT("Root"))
	, NumShots(5)
{
	BasePath.Path = TEXT("/Game/Cinematics/Sequences");
}

