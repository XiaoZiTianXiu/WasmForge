// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UTBBaseCommand.h"
#include "BaseCompositeCommand.generated.h"

/**
 * 
 */
UCLASS(Abstract)
class USERTOOLBOXBASICCOMMAND_API UBaseCompositeCommand : public UUTBBaseCommand
{
	GENERATED_BODY()
public:

	UPROPERTY(EditAnywhere,BlueprintReadWrite, Category="Composite Commands")
	TArray<TObjectPtr<UUTBBaseCommand>>		Commands;
	
	UBaseCompositeCommand()
	{
		Name="Toggle Command";
		Tooltip="This command let you execute sequentially some already registered command, one at a time (placeholder section is a good place to register these commands)";
		Category="Builtin";
	}

	virtual UUTBBaseCommand* CopyCommand(UObject* Owner) const override;

};
