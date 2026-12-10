// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

namespace UE::DisplayCluster::Script
{
	/**
	 * Reports a failure of an nDisplay script function. When called under a script frame (Python, Blueprint, or
	 * ProcessEvent) it raises a script error, which Python turns into a RuntimeError; otherwise it logs an error.
	 * The caller still returns its null/empty/default result.
	 */
	DISPLAYCLUSTERCONFIGURATION_API void RaiseError(const FString& Message);
}
