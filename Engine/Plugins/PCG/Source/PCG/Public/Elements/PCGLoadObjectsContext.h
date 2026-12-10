// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGContext.h"
#include "Async/PCGAsyncLoadingContext.h"
#include "Metadata/PCGAttributePropertySelector.h"

struct FPCGLoadObjectsFromPathContext : public FPCGContext, public IPCGAsyncLoadingContext
{
	PCG_API bool InitializeAndRequestLoad(
		FName InputPinName,
		const FPCGAttributePropertyInputSelector& InputAttributeSelector,
		const TArray<FSoftObjectPath>& StaticObjectPaths,
		bool bPersistAllData,
		bool bSilenceErrorOnEmptyObjectPath,
		bool bSynchronousLoad
	);

	TArray<TTuple<FSoftObjectPath, int32, int32>> PathsToObjectsAndDataIndex;
};