// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Views/IDisplayClusterConfiguratorBuilder.h"


class IDisplayClusterConfiguratorViewportBuilder
	: public IDisplayClusterConfiguratorBuilder
{
public:
	virtual ~IDisplayClusterConfiguratorViewportBuilder() = default;

public:
	virtual void BuildViewport() = 0;

	virtual void ClearViewportSelection() = 0;
};
