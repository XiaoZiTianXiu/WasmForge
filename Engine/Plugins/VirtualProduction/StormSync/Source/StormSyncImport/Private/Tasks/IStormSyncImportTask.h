// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

/** Interface for tasks that need delayed execution */
class IStormSyncImportSubsystemTask
{
public:
	virtual ~IStormSyncImportSubsystemTask() = default;

	virtual void Run() = 0;
};
