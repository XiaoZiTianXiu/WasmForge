// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once 

#include "MassEntityTraitBase.h"
#include "MassReplicationFragments.h"
#include "MassReplicationTrait.generated.h"

#define UE_API MASSREPLICATION_API


UCLASS(MinimalAPI, meta=(DisplayName="Replication"))
class UMassReplicationTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:

	UE_API virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;

	UPROPERTY(EditAnywhere, Category = "Mass|Replication")
	FMassReplicationParameters Params;
};

#undef UE_API
