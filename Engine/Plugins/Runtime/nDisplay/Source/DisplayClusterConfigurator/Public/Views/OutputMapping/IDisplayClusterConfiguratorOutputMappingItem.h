// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Views/IDisplayClusterConfiguratorItem.h"

class IDisplayClusterConfiguratorOutputMappingSlot;

/**
 * The Interface holsd object and setting from Details View
 */
class IDisplayClusterConfiguratorOutputMappingItem
	: public IDisplayClusterConfiguratorItem
{
public:
	virtual ~IDisplayClusterConfiguratorOutputMappingItem() = default;

public:
	virtual const FString& GetNodeName() const = 0;
};
