// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TmvSparseOutputBackend.h"

bool FTmvSparseOutputBackendFactory::RegisterBackendForRhi(ERHIInterfaceType RhiType, FCreator Creator)
{
	if (!Creator)
	{
		return false;
	}
	BackendCreators.Add(RhiType, Creator);
	return true;
}

TSharedPtr<FTmvSparseOutputBackend, ESPMode::ThreadSafe> FTmvSparseOutputBackendFactory::CreateInstanceForRhi(ERHIInterfaceType RhiType)
{
	if (const FCreator* Creator = BackendCreators.Find(RhiType))
	{
		return (*Creator)();
	}
	return nullptr;
}

bool FTmvSparseOutputBackendFactory::HasBackendForRhi(ERHIInterfaceType RhiType) const
{
	return BackendCreators.Contains(RhiType);
}

FTmvSparseOutputBackendFactory* FTmvSparseOutputBackendFactory::Get()
{
	static FTmvSparseOutputBackendFactory Instance;
	return &Instance;
}
