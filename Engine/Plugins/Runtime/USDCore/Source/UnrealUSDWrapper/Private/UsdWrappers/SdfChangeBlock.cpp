// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UsdWrappers/SdfChangeBlock.h"

#include "USDMemory.h"

#if USE_USD_SDK
#include "USDIncludesStart.h"
#include "pxr/usd/sdf/changeBlock.h"
#include "USDIncludesEnd.h"
#endif	  // #if USE_USD_SDK

namespace UE
{
	namespace Internal
	{
		class FSdfChangeBlockImpl
		{
#if USE_USD_SDK
			pxr::SdfChangeBlock SdfChangeBlock;
#endif	  // #if USE_USD_SDK
		};
	}

	FSdfChangeBlock::FSdfChangeBlock()
	{
		FScopedUnrealAllocs UnrealAllocs;
		Impl = MakeUnique<Internal::FSdfChangeBlockImpl>();
	}

	FSdfChangeBlock::~FSdfChangeBlock()
	{
		FScopedUnrealAllocs UnrealAllocs;
		Impl.Reset();
	}
}
