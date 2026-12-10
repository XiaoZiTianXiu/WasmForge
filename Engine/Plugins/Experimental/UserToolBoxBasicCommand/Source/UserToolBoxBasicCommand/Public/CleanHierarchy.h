// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UTBBaseCommand.h"
#include "CleanHierarchy.generated.h"

/**
 * 
 */
UCLASS()
class USERTOOLBOXBASICCOMMAND_API UCleanHierarchy : public UUTBBaseCommand
{
	GENERATED_BODY()
	public:
	UPROPERTY(EditAnywhere,Category="CleanHierarchyCommand")
	TArray<FString> DSMetadataToPreserve;
	UPROPERTY(EditAnywhere,Category="CleanHierarchyCommand")
	bool RemoveEmptyBranches;
	UPROPERTY(EditAnywhere,Category="CleanHierarchyCommand")
	bool RemoveIntermediaryActorsWithoutGeometry;
	UCleanHierarchy();
	virtual void Execute() override;
};
