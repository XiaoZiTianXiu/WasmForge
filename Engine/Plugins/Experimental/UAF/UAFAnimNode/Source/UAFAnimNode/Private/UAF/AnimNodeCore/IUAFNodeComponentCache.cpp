// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodeCore/IUAFNodeComponentCache.h"

#include "Module/AnimNextModuleInstance.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAFAssetInstance.h"

namespace UE::UAF::Private
{
	FUAFAssetInstanceComponent* ResolveNodeComponent(FUAFAnimGraphUpdateContext& Context, UScriptStruct* ComponentStruct)
	{
		FUAFAssetInstance* VariablesOwner = Context.GetVariablesOwner();
		FAnimNextModuleInstance* ModuleInstance = VariablesOwner != nullptr ? VariablesOwner->GetRootInstance() : nullptr;
		return ModuleInstance != nullptr ? &ModuleInstance->GetOrAddComponent(ComponentStruct) : nullptr;
	}
}
