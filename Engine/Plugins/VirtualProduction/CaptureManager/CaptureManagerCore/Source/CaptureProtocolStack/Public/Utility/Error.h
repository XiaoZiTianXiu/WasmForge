// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"

#include "Templates/ValueOrError.h"

#include "Network/Error.h"

#define CPS_CHECK_VOID_RESULT(Function) if (UE::CaptureManager::TProtocolResult<void> Result = Function; Result.HasError()) { return Result.StealError(); }