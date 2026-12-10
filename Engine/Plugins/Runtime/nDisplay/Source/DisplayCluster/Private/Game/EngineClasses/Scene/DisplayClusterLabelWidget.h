// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"

#include "DisplayClusterLabelWidget.generated.h"

/**
 * A base widget to display on actor labels.
 */
UCLASS(Abstract)
class DISPLAYCLUSTER_API UDisplayClusterLabelWidget : public UUserWidget
{
public:
	GENERATED_BODY()

	UFUNCTION(BlueprintImplementableEvent, Category=Label)
	void SetLabelText(const FText& InText);
	
};
