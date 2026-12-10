// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Templates/Function.h"

namespace UE::Mutable::Private::ParallelExecutionUtils
{
    void InvokeBatchParallelFor(int32 Num, TFunctionRef<void(int32)> Body);
    void InvokeBatchParallelForUnbalanced(int32 Num, TFunctionRef<void(int32)> Body);
    void InvokeBatchParallelForSingleThread(int32 Num, TFunctionRef<void(int32)> Body);
}

