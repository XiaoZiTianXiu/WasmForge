// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UTBBaseCommand.h"
#include "Layers/Layer.h"
#include "AssignToLayer.generated.h"

/**
 * 
 */
UCLASS()
class USERTOOLBOXBASICCOMMAND_API UAssignToLayer : public UUTBBaseCommand
{
	GENERATED_BODY()
	public:

	void Execute() override;
	virtual FName GetLayerName(TWeakObjectPtr<ULayer> Layer);
	UAssignToLayer();
};
