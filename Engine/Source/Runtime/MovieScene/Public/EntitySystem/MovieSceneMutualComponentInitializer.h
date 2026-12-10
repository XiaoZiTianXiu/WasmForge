// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE::MovieScene
{

struct FEntityRange;
struct FEntityAllocationWriteContext;

struct IMutualComponentInitializer
{
	virtual ~IMutualComponentInitializer()= default;
	virtual void Run(const FEntityRange& Range, const FEntityAllocationWriteContext& WriteContext) = 0;
};

} // namespace UE::MovieScene
