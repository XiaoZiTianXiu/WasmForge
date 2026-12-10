// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Variables/RigUnit_ResolveUniversalObjectLocator.h"
#include "Module/AnimNextModuleInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_ResolveUniversalObjectLocator)

FRigUnit_ResolveUniversalObjectLocator_Execute()
{
	using namespace UE::UniversalObjectLocator;

	const FAnimNextModuleContextData& ContextData = ExecuteContext.GetContextData<FAnimNextModuleContextData>();

	FResolveParams ResolveParams;
	ResolveParams.Context = ContextData.GetObject();
	FResolveResult Result = Locator.Resolve(ResolveParams);
	Object = Result.SyncGet().Object;
}
