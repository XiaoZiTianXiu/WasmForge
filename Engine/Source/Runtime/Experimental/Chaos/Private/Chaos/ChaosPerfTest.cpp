// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Chaos/ChaosPerfTest.h"

#if CHAOS_PERF_TEST_ENABLED
const TCHAR* FChaosScopedDurationTimeLogger::GlobalLabel = nullptr;
EChaosPerfUnits FChaosScopedDurationTimeLogger::GlobalUnits = EChaosPerfUnits::S;
#endif
