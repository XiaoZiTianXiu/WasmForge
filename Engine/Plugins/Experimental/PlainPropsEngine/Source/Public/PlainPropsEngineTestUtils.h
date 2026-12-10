// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace PlainProps::UE
{
enum class EBindMode : uint8;
enum class EBatchType : uint8;

PLAINPROPSENGINE_API void BindAllTypes(EBindMode Mode, EBatchType BatchType);

}