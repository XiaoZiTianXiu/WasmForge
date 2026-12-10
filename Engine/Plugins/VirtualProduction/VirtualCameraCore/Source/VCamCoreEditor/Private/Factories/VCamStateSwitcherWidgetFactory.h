// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "VCamWidgetFactory.h"
#include "VCamStateSwitcherWidgetFactory.generated.h"

UCLASS()
class UVCamStateSwitcherWidgetFactory : public UVCamWidgetFactory
{
	GENERATED_BODY()
public:
	
	UVCamStateSwitcherWidgetFactory();

	//~ Begin UFactory Interface
	virtual FText GetDisplayName() const override;
	virtual FText GetToolTip() const override;
	//~ End UFactory Interface
};