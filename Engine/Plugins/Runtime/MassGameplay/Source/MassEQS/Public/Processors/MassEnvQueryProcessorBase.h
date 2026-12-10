// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MassProcessor.h"
#include "MassEnvQueryProcessorBase.generated.h"

#define UE_API MASSEQS_API

class UEnvQueryNode;

/** Processor for completing MassEQSSubsystem Requests sent from UMassEnvQueryTest_MassEntityTags */
UCLASS(MinimalAPI, Abstract, meta = (DisplayName = "Mass EQS Processor Base"))
class UMassEnvQueryProcessorBase : public UMassProcessor
{
	GENERATED_BODY()

protected:
	UE_API virtual void InitializeInternal(UObject& Owner, const TSharedRef<FMassEntityManager>& EntityManager);
	
	TSubclassOf<UEnvQueryNode> CorrespondingRequestClass;
	int32 CachedRequestQueryIndex = -1;
};

#undef UE_API
