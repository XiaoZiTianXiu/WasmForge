// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UTBBaseCommand.h"
#include "TabSpawner.generated.h"

/**
 * 
 */
UCLASS()
class USERTOOLBOXBASICCOMMAND_API UTabSpawner : public UUTBBaseCommand
{
	GENERATED_BODY()
	UTabSpawner();
	UPROPERTY(EditAnywhere,Category="TabSpawnerCommand")
	FName TabName;
public:
	virtual void Execute() override;
};
