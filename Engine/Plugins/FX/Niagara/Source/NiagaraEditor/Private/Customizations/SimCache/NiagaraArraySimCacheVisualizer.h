// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "NiagaraCommon.h"
#include "Customizations/NiagaraDataInterfaceSimCacheVisualizer.h"

//#include "NiagaraArraySimCacheVisualizer.generated.h"

/*
 * Provides a custom widget to show the array DI data in the sim cache in a table.
 */
class FNiagaraArraySimCacheVisualizer : public INiagaraDataInterfaceSimCacheVisualizer
{
public:
	FNiagaraArraySimCacheVisualizer(UClass* InArrayDIClass)
		: ArrayDIClass(InArrayDIClass)
	{
	}
	virtual ~FNiagaraArraySimCacheVisualizer() override = default;
	
	virtual TSharedPtr<SWidget> CreateWidgetFor(const UObject* CachedData, TSharedPtr<FNiagaraSimCacheViewModel> ViewModel) override;

protected:
	UClass* ArrayDIClass = nullptr;
};
