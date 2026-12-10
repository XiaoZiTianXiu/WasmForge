// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"

class AActor;
class UDataLayerInstance;
class UExternalDataLayerAsset;

/**
 * The module holding all of the UI related pieces for DataLayer management
 */
class IDataLayerEditorModule : public IModuleInterface
{
public:
	virtual ~IDataLayerEditorModule() = default;
	virtual bool AddActorToDataLayers(AActor* Actor, const TArray<UDataLayerInstance*>& DataLayers) = 0;
	virtual void SetActorEditorContextCurrentExternalDataLayer(const UExternalDataLayerAsset* InExternalDataLayerAsset) = 0;
};
