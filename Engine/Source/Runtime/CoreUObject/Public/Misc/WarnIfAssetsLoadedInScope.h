// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UObject/SoftObjectPath.h"

class UObject;
struct FProgramCounterSymbolInfo;
struct FAssetData;

#if WITH_EDITOR

class FWarnIfAssetsLoadedInScope : public FNoncopyable
{
public:
    COREUOBJECT_API FWarnIfAssetsLoadedInScope();
	COREUOBJECT_API FWarnIfAssetsLoadedInScope(TConstArrayView<FAssetData> InSpecificAssets);

    COREUOBJECT_API ~FWarnIfAssetsLoadedInScope();
	
private:
	bool IsEnabled() const;
    void OnAssetLoaded(UObject* InObject);

private:
    FDelegateHandle AssetsLoadedHandle;
    TConstArrayView<FAssetData> SpecificAssets;

    struct FLoadEvent
    {
        FSoftObjectPath ObjectPath;
        TArray<FProgramCounterSymbolInfo> Callstack;
    };

    TArray<FLoadEvent> ObjectsLoaded;
};

#endif
