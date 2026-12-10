// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_EDITOR

#include "ActorEditorContext/ScopedActorEditorContextSetExternalDataLayerAsset.h"
#include "Subsystems/ActorEditorContextSubsystem.h"
#include "WorldPartition/DataLayer/IDataLayerEditorModule.h"
#include "Modules/ModuleManager.h"

FScopedActorEditorContextSetExternalDataLayerAsset::FScopedActorEditorContextSetExternalDataLayerAsset(const UExternalDataLayerAsset* InExternalDataLayerAsset)
{
	const bool bDuplicateContext = true;
	UActorEditorContextSubsystem::Get()->PushContext(bDuplicateContext);
	IDataLayerEditorModule& DataLayerEditorModule = FModuleManager::LoadModuleChecked<IDataLayerEditorModule>("DataLayerEditor");
	DataLayerEditorModule.SetActorEditorContextCurrentExternalDataLayer(InExternalDataLayerAsset);
}

FScopedActorEditorContextSetExternalDataLayerAsset::~FScopedActorEditorContextSetExternalDataLayerAsset()
{
	UActorEditorContextSubsystem::Get()->PopContext();
}

#endif