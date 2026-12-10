// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::Trace::Tests
{

void TraceWriterTest0(const TCHAR* TraceFile);
void TraceWriterTest1(const TCHAR* TraceFile);
void TraceWriterTest2a(const TCHAR* TraceFile);
void TraceWriterTest2b(const TCHAR* TraceFile);
void TraceWriterTest3(const TCHAR* TraceFile);
void TraceWriterTestCpuProfiler(const TCHAR* TraceFile);

} // namespace UE::Trace::Tests
