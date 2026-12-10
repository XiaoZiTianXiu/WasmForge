// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UTBBaseCommand.h"
#include "UObject/NoExportTypes.h"
#include "UserToolBoxBaseBlueprint.generated.h"

/**
 * 
 */


UCLASS(Abstract, hideCategories=(Object),Blueprintable, meta = (ShowWorldContextPin))
class USERTOOLBOXCORE_API UUserToolBoxBaseBlueprint : public UUTBBaseCommand
{
	GENERATED_BODY()
	public:


	UFUNCTION(BlueprintImplementableEvent)
	void Command() ;

	virtual void Execute() override;
};


