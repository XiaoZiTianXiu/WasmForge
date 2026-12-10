// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "UObject/Object.h"
#include "ISourceControlChangelist.h"

#include "SourceControlMenuContext.generated.h"

/**
 * Source control window menu context providing information for menu extenders.
 */
UCLASS(MinimalAPI)
class USourceControlMenuContext : public UObject
{
	GENERATED_BODY()
public:

	USourceControlMenuContext(const FObjectInitializer& ObjectInitializer)
		: Super(ObjectInitializer)
	{
		
	}

	UPROPERTY()
	TArray<FString> SelectedFiles;

	FSourceControlChangelistPtr SelectedChangelist;
};
