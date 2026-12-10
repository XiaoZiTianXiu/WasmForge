// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "UObject/Object.h"
#include "Engine/AssetUserData.h"
#include "AnimSequenceLevelSequenceLink.generated.h"

class ULevelSequence;

/** Link To Level Sequence That may be driving the anim sequence*/
UCLASS(BlueprintType, MinimalAPI)
class UAnimSequenceLevelSequenceLink : public UAssetUserData
{
	GENERATED_UCLASS_BODY()

public:
	//~ Begin UObject

	virtual bool IsEditorOnly() const override { return true; }

	/**
	 * A duplicated anim sequence must not claim the original's level sequence, so the copied back-link clears
	 * itself (outside PIE duplication). Renames are unaffected: they do not duplicate, and the rename fixup
	 * rewrites PathToLevelSequence. The level sequence side of a level sequence duplication is handled by
	 * ULevelSequence::PostDuplicateEvent instead (see FMovieSceneToolsModule).
	 */
	LEVELSEQUENCE_API virtual void PostDuplicate(const bool bInDuplicateForPIE) override;

	//~ End UObject

	UPROPERTY(BlueprintReadWrite, Category = Property)
	FGuid SkelTrackGuid;

	UPROPERTY(BlueprintReadWrite, AssetRegistrySearchable, Category = Property)
	FSoftObjectPath PathToLevelSequence;

	LEVELSEQUENCE_API void SetLevelSequence(ULevelSequence* InLevelSequence);
	LEVELSEQUENCE_API ULevelSequence* ResolveLevelSequence();
};
