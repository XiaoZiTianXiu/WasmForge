// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class UDisplayClusterConfigurationData;


class IDisplayClusterConfigurationDataParser
{
public:
	virtual ~IDisplayClusterConfigurationDataParser() = default;

public:
	// Load data from a specified file
	virtual UDisplayClusterConfigurationData* LoadData(const FString& FilePath, UObject* Owner = nullptr) = 0;

	// Save data to a specified file
	virtual bool SaveData(const UDisplayClusterConfigurationData* ConfigData, const FString& FilePath) = 0;

	// Convert configuration to string
	virtual bool AsString(const UDisplayClusterConfigurationData* ConfigData, FString& OutString) = 0;
};
