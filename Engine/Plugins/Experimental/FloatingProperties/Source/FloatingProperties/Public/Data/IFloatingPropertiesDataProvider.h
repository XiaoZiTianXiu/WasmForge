// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Templates/SharedPointerFwd.h"

class FOnSelectionChanged;
class IFloatingPropertiesWidgetContainer;
class USelection;
class UWorld;

class IFloatingPropertiesDataProvider
{
public:
	/** Must provide consistent shared refs. Same container, same ref. */
	virtual TArray<TSharedRef<IFloatingPropertiesWidgetContainer>> GetWidgetContainers() = 0;

	virtual USelection* GetActorSelection() const = 0;

	virtual USelection* GetComponentSelection() const = 0;

	virtual UWorld* GetWorld() const = 0;

	virtual bool IsWidgetVisibleInContainer(TSharedRef<IFloatingPropertiesWidgetContainer> InContainer) const = 0;
};
