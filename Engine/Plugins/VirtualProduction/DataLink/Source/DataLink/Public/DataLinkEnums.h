// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "DataLinkEnums.generated.h"

namespace UE::DataLink
{
	enum class EGraphCompileStatus : uint8
	{
		Unknown,
		Warning,
		Error,
		UpToDate,
	};

} // UE::DataLink

UENUM()
enum class EDataLinkExecutionResult : uint8
{
	Failed,
	Succeeded,
};

UENUM()
enum class EDataLinkExecutionReply : uint8
{
	Unhandled,
	Handled,
};
