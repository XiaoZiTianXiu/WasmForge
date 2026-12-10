// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GameFramework/Volume.h"

#include "PCGVolume.generated.h"

#define UE_API PCG_API

class UPCGComponent;

UCLASS(MinimalAPI, BlueprintType, DisplayName = "PCG Volume")
class APCGVolume : public AVolume
{
	GENERATED_BODY()

public:
	UE_API APCGVolume(const FObjectInitializer& ObjectInitializer);

	//~ Begin AActor Interface
#if WITH_EDITOR
	UE_API virtual bool GetReferencedContentObjects(TArray<UObject*>& Objects) const override;
	virtual FName GetCustomIconName() const { return NAME_None; }
#endif // WITH_EDITOR
	//~ End AActor Interface

	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = PCG)
	TObjectPtr<UPCGComponent> PCGComponent;
};

#undef UE_API
