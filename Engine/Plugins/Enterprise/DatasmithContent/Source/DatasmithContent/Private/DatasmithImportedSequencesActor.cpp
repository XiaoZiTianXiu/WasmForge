// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DatasmithImportedSequencesActor.h"
#include "CoreMinimal.h"
#include "LevelSequence.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DatasmithImportedSequencesActor)

ADatasmithImportedSequencesActor::ADatasmithImportedSequencesActor(const FObjectInitializer& Init)
	: Super(Init)
{
	USceneComponent* SceneComponent = CreateDefaultSubobject<USceneComponent>(TEXT("SceneComp"));
	RootComponent = SceneComponent;
}

void ADatasmithImportedSequencesActor::PlayLevelSequence(ULevelSequence* SequenceToPlay)
{
    if(SequenceToPlay)
    {
        UE_LOGF(LogTemp, Log, "Play %ls", *SequenceToPlay->GetName());
    }
}
