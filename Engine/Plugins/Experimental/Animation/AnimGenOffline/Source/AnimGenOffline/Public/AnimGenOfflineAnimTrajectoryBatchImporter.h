// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "AnimGenOfflineBatchImporter.h"
#include "AnimGenOfflineGeneratorSection.h"
#include "AnimGenOfflineAnimTrajectoryBatchImporter.generated.h"

#define UE_API ANIMGENOFFLINE_API

UCLASS(MinimalAPI, DisplayName="Anim Sequence Trajectory Importer")
class UAnimGenOfflineAnimTrajectoryBatchImporter : public UAnimGenOfflineBatchImporter
{
	GENERATED_BODY()

public:
	//~ Begin UAnimGenOfflineBatchImporter overrides.
	virtual bool IsReadyToImport() const override;
	virtual int32 GetNumCharactersToImport() const override;
	virtual bool CreateCharacter(ISequencer& Sequencer, int32 CharacterIndex, FGuid& OutGeneratorActorGuid, AActor*& OutRootActor,
	                             UMovieSceneFolder*& OutFolder) override;
	//~ End UAnimGenOfflineBatchImporter overrides.

	UE_API void SetAnimSequences(TConstArrayView<TSoftObjectPtr<UAnimSequence>> InAnimSequences);
	UE_API int32 GetNumAnimSequences() const;
	UE_API TSoftObjectPtr<UAnimSequence>& GetAnimSequence(int32 Index);

private:
	// The list of animation sequences to import the trajectories from.
	UPROPERTY(EditAnywhere, Category="Import Settings")
	TArray<TSoftObjectPtr<UAnimSequence>> AnimSequences;
};

#undef UE_API
