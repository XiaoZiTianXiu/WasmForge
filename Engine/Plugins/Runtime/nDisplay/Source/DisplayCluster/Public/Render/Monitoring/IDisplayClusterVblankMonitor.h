// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"


/**
 * V-blank monitor interface
 */
class IDisplayClusterVblankMonitor
{
public:
	virtual ~IDisplayClusterVblankMonitor() = default;

public:
	/** Start monitoring */
	virtual bool StartMonitoring() = 0;

	/** Stop monitoring */
	virtual bool StopMonitoring() = 0;

	/** Returns true if currently monitoring */
	virtual bool IsMonitoring() = 0;

	/** Returns true if last and next expected V-blank timestamps are known */
	virtual bool IsVblankTimeDataAvailable() = 0;

	/** Returns last V-blank timestamp */
	virtual double GetLastVblankTime() = 0;

	/** Returns next expected V-blank timestamp */
	virtual double GetNextVblankTime() = 0;
};
