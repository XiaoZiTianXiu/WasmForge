// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"


class IDisplayClusterConfiguratorItem
	: public TSharedFromThis<IDisplayClusterConfiguratorItem>
{
public:
	virtual ~IDisplayClusterConfiguratorItem() = default;

public:
	/** Get the object represented by this item, if any */
	virtual UObject* GetObject() const = 0;

	virtual void OnSelection() = 0;

	virtual bool IsSelected() = 0;
};
