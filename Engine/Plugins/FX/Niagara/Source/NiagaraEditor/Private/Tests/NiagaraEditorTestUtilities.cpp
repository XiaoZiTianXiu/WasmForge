// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "NiagaraEditorTestUtilities.h"
#include "NiagaraSystem.h"
#include "NiagaraEmitter.h"
#include "ViewModels/NiagaraSystemViewModel.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEmitterFactoryNew.h"
#include "NiagaraEditorUtilities.h"

#include "Modules/ModuleManager.h"
#include "AssetRegistry/AssetRegistryModule.h"

UNiagaraEmitter* FNiagaraEditorTestUtilities::CreateEmptyTestEmitter()
{
	UNiagaraEmitter* Emitter = NewObject<UNiagaraEmitter>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
	UNiagaraEmitterFactoryNew::InitializeEmitter(Emitter, false);

	return Emitter;
}

UNiagaraSystem* FNiagaraEditorTestUtilities::CreateTestSystemForEmitter(UNiagaraEmitter* Emitter)
{
	UNiagaraSystem* System = NewObject<UNiagaraSystem>(GetTransientPackage(), NAME_None, RF_Transient | RF_Transactional);
	// Exercise the same System State setup as newly created editor systems.
	UNiagaraSystemFactoryNew::InitializeSystem(System, true);
	FNiagaraEditorUtilities::AddEmitterToSystem(*System, *Emitter, Emitter->GetExposedVersion().VersionGuid);
	return System;
}

TSharedRef<FNiagaraSystemViewModel> FNiagaraEditorTestUtilities::CreateTestSystemViewModelForEmitter(UNiagaraEmitter* Emitter)
{
	UNiagaraSystem* System = CreateTestSystemForEmitter(Emitter);

	FNiagaraSystemViewModelOptions SystemViewModelOptions;
	SystemViewModelOptions.bCanAutoCompile = false;
	SystemViewModelOptions.bCanSimulate = false;

	TSharedRef<FNiagaraSystemViewModel> SystemViewModel = MakeShared<FNiagaraSystemViewModel>();
	SystemViewModel->Initialize(*System, SystemViewModelOptions);

	return SystemViewModel;
}

UNiagaraEmitter* FNiagaraEditorTestUtilities::LoadEmitter(FString AssetPath)
{
	const FAssetRegistryModule& AssetRegistryModule = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
	const FAssetData AssetData = AssetRegistryModule.Get().GetAssetByObjectPath(FSoftObjectPath(AssetPath));
	return Cast<UNiagaraEmitter>(AssetData.GetAsset());
}
