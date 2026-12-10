// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Net/Core/Connection/NetResult.h"
#include "ReplayResult.generated.h"

UENUM()
enum class EReplayResult : uint32
{
	Success,
	ReplayNotFound,
	Corrupt,
	UnsupportedCheckpoint,
	GameSpecific,
	InitConnect,
	LoadMap,
	Serialization,
	StreamerError,
	ConnectionClosed,
	MissingArchive,
	Unknown,
};

DECLARE_NETRESULT_ENUM(EReplayResult);

ENGINE_API const TCHAR* LexToString(EReplayResult Result);