// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BaseCompositeCommand.h"
#include "UTBBaseCommand.h"
#include "CompositeCommand.generated.h"

/**
 * 
 */

UCLASS(Blueprintable)
class USERTOOLBOXBASICCOMMAND_API UCompositeCommand : public UBaseCompositeCommand
{
	GENERATED_BODY()
	public:


	virtual void Execute() override;
	UCompositeCommand()
	{
		Name="Composite Command";
		Tooltip="This command let you execute sequentially other already set command (the placeholder section is a good place to register these commands";
		Category="Utility";
	}


};
