// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if !defined(HORDE_API)
#define HORDE_API
#endif

#include "Containers/UnrealString.h"

struct FHorde
{
	// Gets the server URL. Equivalent to calling IDesktopPlatform::GetHordeUrl().
	HORDE_API static bool GetServerUrl(FString& OutUrl, FString* OutUrlConfigSource = nullptr);

	// Settings available from the environment when running under a job
	HORDE_API static FString GetTemplateName();
	HORDE_API static FString GetTemplateId();
	HORDE_API static FString GetServerURL();
	HORDE_API static FString GetJobId();
	HORDE_API static FString GetJobURL();
	HORDE_API static FString GetStepId();
	HORDE_API static FString GetStepURL();
	HORDE_API static FString GetStepName();
	HORDE_API static FString GetBatchId();
};

