// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "Modules/ModuleInterface.h"
#include "Templates/SubclassOf.h"
#include "UAF/UAFAssetData.h"
#include "UObject/UObjectGlobals.h"

#define UE_API UAFCONTROLRIG_API

namespace UE::UAF::ControlRig
{

struct FAnimNextControlRigVariableProvider;

class FAnimNextControlRigModule : public IModuleInterface
{
public:
	UE_API virtual void StartupModule() override;
	UE_API virtual void ShutdownModule() override;

	// Register asset class -> graph factory mappings
	UE_API void RegisterGraphFactories() const;

	// Register asset class -> system factory mappings
	UE_API void RegisterSystemFactories() const;

	UE_API void RegisterAssetData();
	UE_API void UnregisterAssetData() const;

#if WITH_EDITOR
	using FReplacementObjectMap = FCoreUObjectDelegates::FReplacementObjectMap;
	DECLARE_TS_MULTICAST_DELEGATE_OneParam(FOnObjectsReinstanced, const FReplacementObjectMap&);
	static UE_API FOnObjectsReinstanced OnObjectsReinstanced;

	FDelegateHandle OnObjectsReinstancedHandle;

	TSharedPtr<FAnimNextControlRigVariableProvider> VariableProvider;
#endif

#if WITH_EDITORONLY_DATA
	FTopLevelAssetPath ControlRigBlueprintClassPath;
#endif
	FTopLevelAssetPath ControlRigBlueprintGeneratedClassPath;
	FTopLevelAssetPath ControlRigRuntimeAssetPath;
};

} // end namespace

#undef UE_API
