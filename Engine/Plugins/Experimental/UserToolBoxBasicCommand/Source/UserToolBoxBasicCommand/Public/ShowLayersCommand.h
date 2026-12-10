// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UTBBaseCommand.h"
#include "ShowLayersCommand.generated.h"

/**
 * 
 */
UCLASS()
class USERTOOLBOXBASICCOMMAND_API UShowLayersCommand : public UUTBBaseCommand
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="LayerCommand")
	TArray<FName>	Layers;

	UPROPERTY(EditAnywhere,BlueprintReadWrite,Category="LayerCommand")
	bool bIsolate=false;
	UShowLayersCommand();
	virtual bool DisplayParameters() override;
	virtual void Execute() override;
};
