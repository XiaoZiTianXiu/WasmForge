// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/ValueRuntime/ValueBundle.h"

namespace UE::UAF
{
	FValueBundle::FValueBundle(const FValueBundle& Other)
		: NamedSet(Other.NamedSet)
		, BoundMaps(Other.BoundMaps)
		, UnboundMaps(Other.UnboundMaps)
		, ValueSpace(Other.ValueSpace)
		, ReallocFun(Other.ReallocFun)
	{
	}

	FValueBundle::FValueBundle(FValueBundle&& Other)
		: NamedSet(Other.NamedSet)
		, BoundMaps(MoveTemp(Other.BoundMaps))
		, UnboundMaps(MoveTemp(Other.UnboundMaps))
		, ValueSpace(Other.ValueSpace)
		, ReallocFun(Other.ReallocFun)
	{
	}

	FValueBundle::FValueBundle(const FNamedSetSchema& InNamedSet, FReallocFun InReallocFun)
		: NamedSet(&InNamedSet)
		, BoundMaps(InNamedSet, InReallocFun)
		, UnboundMaps(InReallocFun)
		, ReallocFun(InReallocFun)
	{
		check(InReallocFun != nullptr);
	}

	// Both map collections carry their own unset state, and everything else stays at its default
	FValueBundle::FValueBundle(FIntrusiveUnsetOptionalState Tag)
		: BoundMaps(Tag)
		, UnboundMaps(Tag)
	{
	}

	FValueBundle& FValueBundle::operator=(const FValueBundle& Other)
	{
		if (this != &Other)
		{
			checkf(ReallocFun != nullptr, TEXT("When we copy from another collection, we retain our original allocator"));

			// Assigning each collection frees whatever it was holding
			NamedSet = Other.NamedSet;
			BoundMaps = Other.BoundMaps;
			UnboundMaps = Other.UnboundMaps;
			ValueSpace = Other.ValueSpace;
		}

		return *this;
	}

	FValueBundle& FValueBundle::operator=(FValueBundle&& Other)
	{
		if (this != &Other)
		{
			checkf(ReallocFun == Other.ReallocFun, TEXT("When we move from another collection, our allocators must match"));

			// Assigning each collection frees whatever it was holding
			NamedSet = Other.NamedSet;
			BoundMaps = MoveTemp(Other.BoundMaps);
			UnboundMaps = MoveTemp(Other.UnboundMaps);
			ValueSpace = Other.ValueSpace;
		}

		return *this;
	}
}
