// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

/**
 * Implements the launcher project path utilities.
 */
class FLauncherProjectPath
{
public:

	/**
	 * Gets the name of the Unreal project to use.
	 */
	static FString GetProjectName(const FString& ProjectPath);

	/**
	 * Gets the base project path for the project (e.g. Samples/Showcases/MyShowcase)
	 */
	static FString GetProjectBasePath(const FString& ProjectPath);

};
