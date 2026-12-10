// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Settings/DisplayClusterConfiguratorOutputMappingSettings.h"
#include "Views/IDisplayClusterConfiguratorView.h"

class UTexture;

// The view's settings live in UDisplayClusterConfiguratorOutputMappingSettings; these names predate it.
using FOutputMappingSettings = FDisplayClusterOutputMappingCanvasSettings;
using EHostArrangementType = EDisplayClusterHostArrangementType;
using FHostNodeArrangementSettings = FDisplayClusterHostArrangementSettings;
using FNodeAlignmentSettings = FDisplayClusterNodeAlignmentSettings;

/**
 * The Interface for controll the Output Mapping Мiew
 */
class IDisplayClusterConfiguratorViewOutputMapping
	: public IDisplayClusterConfiguratorView
{
public:
	virtual ~IDisplayClusterConfiguratorViewOutputMapping() = default;

public:
	DECLARE_MULTICAST_DELEGATE(FOnOutputMappingBuilt);

	using FOnOutputMappingBuiltDelegate = FOnOutputMappingBuilt::FDelegate;

public:
	virtual void Cleanup() = 0;

	/** The Get*Settings functions return the members of the UDisplayClusterConfiguratorOutputMappingSettings CDO. */
	virtual const FOutputMappingSettings& GetOutputMappingSettings() const = 0;
	virtual FOutputMappingSettings& GetOutputMappingSettings() = 0;

	virtual const FHostNodeArrangementSettings& GetHostArrangementSettings() const = 0;
	virtual FHostNodeArrangementSettings& GetHostArrangementSettings() = 0;

	virtual const FNodeAlignmentSettings& GetNodeAlignmentSettings() const = 0;
	virtual FNodeAlignmentSettings& GetNodeAlignmentSettings() = 0;

	virtual FOnOutputMappingBuilt& GetOnOutputMappingBuiltDelegate() = 0;
	virtual FDelegateHandle RegisterOnOutputMappingBuilt(const FOnOutputMappingBuiltDelegate& Delegate) = 0;
	virtual void UnregisterOnOutputMappingBuilt(FDelegateHandle DelegateHandle) = 0;

	virtual void FindAndSelectObjects(const TArray<UObject*>& ObjectsToSelect) = 0;

	virtual void JumpToObject(UObject* InObject) = 0;
};
