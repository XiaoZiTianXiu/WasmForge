// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/Actor.h"
#include "DatasmithImportedSequencesActor.generated.h"

#define UE_API DATASMITHCONTENT_API

class ULevelSequence;

UCLASS(MinimalAPI)
class ADatasmithImportedSequencesActor : public AActor
{
public:

	GENERATED_BODY()

	UE_API ADatasmithImportedSequencesActor(const FObjectInitializer& Init);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "ImportedSequences")
	TArray<TObjectPtr<ULevelSequence>> ImportedSequences;

    UFUNCTION(BlueprintCallable, Category="ImportedSequences")
	UE_API void PlayLevelSequence(ULevelSequence* SequenceToPlay);
};

#undef UE_API
