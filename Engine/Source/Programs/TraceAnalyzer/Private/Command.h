// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE
{
namespace TraceAnalyzer
{

struct FCommand
{
	const TCHAR* Name;
	const TCHAR* Description;
	int32 (*Main)(int32, TCHAR const* const*);
};

} // namespace TraceAnalyzer
} // namespace UE
