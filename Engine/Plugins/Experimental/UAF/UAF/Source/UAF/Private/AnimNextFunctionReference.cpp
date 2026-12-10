// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNextFunctionReference.h"
#include "RigVMCore/RigVMGraphFunctionDefinition.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(AnimNextFunctionReference)

FAnimNextFunctionReference FAnimNextFunctionReference::FromHeader(const FRigVMGraphFunctionHeader& InHeader, const UObject* InAsset)
{
	FAnimNextFunctionReference Ref;
	// Function identity Guid, not Variant.Guid — variant Guids are shared across variants of the same function.
	Ref.FunctionGuid = InHeader.LibraryPointer.GetGuid();
#if WITH_EDITORONLY_DATA
	Ref.EventName = FName(UE::UAF::MakeInternalCallEventName(InHeader.Name.ToString()));
#endif
	Ref.Object = InAsset;
	return Ref;
}

#if WITH_EDITORONLY_DATA
FAnimNextFunctionReference FAnimNextFunctionReference::FromEventName(FName InEventName, const UObject* InAsset)
{
	FAnimNextFunctionReference Ref;
	Ref.EventName = InEventName;
	Ref.Object = InAsset;
	return Ref;
}
#endif
