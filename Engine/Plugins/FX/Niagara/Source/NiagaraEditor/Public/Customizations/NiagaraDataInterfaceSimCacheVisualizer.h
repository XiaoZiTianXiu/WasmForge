// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#define UE_API NIAGARAEDITOR_API

class FNiagaraSimCacheViewModel;
class SWidget;

/**
 * Implementations can be registered with the niagara editor module to provide custom visualizations for data interfaces stored in sim caches.
 * This is needed since data interfaces can store any custom uobject, so the sim cache editor has no knowledge how to display the data stored within.
 *
 * See FNiagaraDataChannelCacheVisualizer for an example implementation.
 */
class INiagaraDataInterfaceSimCacheVisualizer
{
public:
	virtual ~INiagaraDataInterfaceSimCacheVisualizer() = default;
	
	UE_API virtual TSharedPtr<SWidget> CreateWidgetFor(const UObject* CachedData, TSharedPtr<FNiagaraSimCacheViewModel> ViewModel);
};

#undef UE_API
