// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

DECLARE_LOG_CATEGORY_EXTERN(LogUninstallHelper, Log, All);

namespace UninstallHelper
{
	enum class EReturnCode : int32
	{
		Success = 0,
		UnknownError,
		ArgumentError,
		UnknownAppName,
		InvalidInstallDir,
		ExecActionFailed,
		DiskOperationFailed,

		Crash = 255
	};
}