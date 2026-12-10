// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Views/IDisplayClusterConfiguratorView.h"

class IMessageLogListing;

class IDisplayClusterConfiguratorViewLog
	: public IDisplayClusterConfiguratorView
{
public:
	virtual ~IDisplayClusterConfiguratorViewLog() = default;

public:
	enum class EVerbosityLevel
	{
		Log,
		Warning,
		Error
	};

public:
	virtual TSharedRef<IMessageLogListing> GetMessageLogListing() const = 0;

	virtual TSharedRef<IMessageLogListing> CreateLogListing() = 0;

	virtual void Log(const FText& Message, EVerbosityLevel Verbosity = EVerbosityLevel::Log) = 0;
};
