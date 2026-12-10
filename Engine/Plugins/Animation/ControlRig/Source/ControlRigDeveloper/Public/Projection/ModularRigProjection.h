// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "ModularRigModel.h"
#include "RigVMCore/RigVMPropertyBag.h"

class IControlRigRuntimeAssetInterface;

#define UE_API CONTROLRIGDEVELOPER_API

/**
 * A transient, self-contained copy of a modular rig's authored state: the module model plus the
 * rig's variables. It is derived, never owned by the asset. Today it comes from a runtime asset; 
 * the same shape will be produced from Verse source, so two projections of one rig can be diffed
 * against each other and compiled back onto the asset, whichever side they came from.
 */
class FModularRigProjection
{
public:

	UE_API static FModularRigProjection Make(const IControlRigRuntimeAssetInterface* InRuntimeAsset);

	const FName& GetName() const { return Name; }
	FName& GetName() { return Name; }

	const FString& GetDescription() const { return Description; }
	FString& GetDescription() { return Description; }

	const FRigVMPropertyBag& GetVariables() const { return Variables; }
	FRigVMPropertyBag& GetVariables() { return Variables; }

	const FModularRigModel& GetModel() const { return Model; }
	FModularRigModel& GetModel() { return Model; }

private:

	FName Name = NAME_None;	
	FString Description;
	FRigVMPropertyBag Variables;
	FModularRigModel Model;
};

#undef UE_API
