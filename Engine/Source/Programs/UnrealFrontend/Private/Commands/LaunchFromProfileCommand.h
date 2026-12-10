// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FLaunchFromProfileCommand
{
public:

	/**
	* Executes the command.
	* Use '-PROFILENAME=' command line argument to specify the name of a profile to use for this command.
	*/
	void Run(const FString& Params);

protected:

	/**
	* Logs out the messages from the launcher worker.  Used in a delegate.
	*/
	static void MessageReceived(const FString& InMessage);

	void LaunchCompleted(bool Outcome, double ExecutionTime, int32 ReturnCode);
	void LaunchCanceled(double ExecutionTime);

private:
	bool bTestRunning;
};
