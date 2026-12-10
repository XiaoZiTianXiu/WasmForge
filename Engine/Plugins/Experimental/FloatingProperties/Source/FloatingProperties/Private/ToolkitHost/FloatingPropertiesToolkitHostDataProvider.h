// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Data/IFloatingPropertiesDataProvider.h"
#include "Templates/SharedPointer.h"

class IToolkitHost;

class FFloatingPropertiesToolkitHostDataProvider : public IFloatingPropertiesDataProvider
{
public:
	FFloatingPropertiesToolkitHostDataProvider(TSharedRef<IToolkitHost> InToolkitHost);
	virtual ~FFloatingPropertiesToolkitHostDataProvider() = default;

	//~ Begin IFloatingPropertiesDataProvider
	virtual USelection* GetActorSelection() const override;
	virtual USelection* GetComponentSelection() const override;
	virtual UWorld* GetWorld() const override;
	//~ End IFloatingPropertiesDataProvider

protected:
	TWeakPtr<IToolkitHost> ToolkitHostWeak;
};
