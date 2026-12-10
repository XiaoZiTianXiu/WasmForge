// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_VERSE_VM || defined(__INTELLISENSE__)

#include "Templates/FunctionFwd.h"

class FJsonValue;

namespace Verse
{
struct FRunningContext;
struct VType;
struct VValue;

using FFromJsonCallback = TFunctionRef<VValue(
	FRunningContext,
	const FJsonValue&,
	VType&)>;
} // namespace Verse

#endif
