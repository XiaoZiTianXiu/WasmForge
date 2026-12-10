// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

class FUserInterfaceCommand
{
public:
	/** Executes the command. */
	static void Run(bool bFrontendMode, const FString& TraceFileToOpen);

protected:
	/**
	 * Initializes the Slate application.
	 */
	static void InitializeSlateApplication(bool bFrontendMode, const FString& TraceFileToOpen);

	/**
	 * Shuts down the Slate application.
	 */
	static void ShutdownSlateApplication();
};
