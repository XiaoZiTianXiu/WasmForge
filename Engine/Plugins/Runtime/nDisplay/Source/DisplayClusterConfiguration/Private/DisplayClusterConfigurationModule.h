// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "IDisplayClusterConfiguration.h"

class UDisplayClusterConfigurationData;


/**
 * Display Cluster configuration module
 */
class FDisplayClusterConfigurationModule :
	public IDisplayClusterConfiguration
{
public:
	//////////////////////////////////////////////////////////////////////////////////////////////
	// IDisplayClusterConfiguration
	//////////////////////////////////////////////////////////////////////////////////////////////

	virtual void SetIsSnapshotTransacting(bool bIsSnapshot) override;
	virtual bool IsTransactingSnapshot() const override;
	virtual EDisplayClusterConfigurationVersion GetConfigVersion(const FString& FilePath) override;
	virtual UDisplayClusterConfigurationData* LoadConfig(const FString& FilePath, UObject* Owner = nullptr) override;
	virtual bool SaveConfig(const UDisplayClusterConfigurationData* Config, const FString& FilePath) override;
	virtual bool ConfigAsString(const UDisplayClusterConfigurationData* Config, FString& OutString) const override;

private:
	/** Snapshot state */
	bool bIsSnapshot = false;
};
