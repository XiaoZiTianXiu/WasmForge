// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "BindableValue/UAFFunctionCall.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNode.h"
#include "UAF/AnimNodeCore/UAFModifierAnimNodeDesc.h"

#include "UAFCallFunctionNode.generated.h"

#define UE_API UAFANIMNODE_API

namespace UE::UAF
{
	// The update point at which a call function node calls its function
	UENUM()
	enum class EUAFCallFunctionSite : uint8
	{
		// Called once, when the node is created, before its children are created
		// A node instance is created when its branch is built, so this fires again when the branch is rebuilt.
		OnCreate,

		// Called every update, before the input updates
		PreUpdate,

		// Called every update, after the input updates
		PostUpdate,
	};

	/**
	 * FUAFCallFunctionNodeDesc
	 *
	 * Anim node shared data for calling a RigVM function on a UAF asset.
	 */
	USTRUCT(DisplayName = "Call RigVM Function")
	struct FUAFCallFunctionNodeDesc : public FUAFModifierAnimNodeDesc
	{
		GENERATED_BODY()

		// The function to call and the values for its inputs. Any return value is discarded.
		UPROPERTY(EditAnywhere, Category = Properties, meta = (DisplayName = "Function"))
		FUAFFunctionCall FunctionCall;

		// The update point at which the function is called
		UPROPERTY(EditAnywhere, Category = Properties)
		EUAFCallFunctionSite CallSite = EUAFCallFunctionSite::OnCreate;

#if WITH_EDITORONLY_DATA
		UPROPERTY(meta = (SkipBindingTraversal))
		FAnimNextFunctionReference FunctionReference_DEPRECATED;

		void PostSerialize(const FArchive& Ar);

		// Imports with deprecated properties included, so text saved before FunctionCall existed still loads its function.
		bool ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText);
#endif

		// FUAFAnimNodeDesc impl
		UE_API virtual FUAFAnimNodePtr CreateInstance(FUAFAnimGraphUpdateContext& Context) const override;

	private:
#if WITH_EDITORONLY_DATA
		void UpgradeDeprecatedFunction();
#endif
	};

	/**
	 * FUAFCallFunctionNode
	 *
	 * Calls a RigVM function at the configured update point. The input passes through untouched,
	 * so the call is the node's only effect. The call is fire and forget: its arguments are read from
	 * the variables owner and it consumes no return value.
	 */
	struct FUAFCallFunctionNode : public FUAFModifierAnimNode
	{
		typedef FUAFCallFunctionNodeDesc DescType;

		UE_API FUAFCallFunctionNode(FUAFAnimGraphUpdateContext& Context, const FUAFCallFunctionNodeDesc& InDesc, const FUAFAnimNodePtr& Child = nullptr);

		// FUAFAnimNode impl
		UE_API virtual void PreUpdate(FUAFAnimGraphUpdateContext& Context) override;
		UE_API virtual void PostUpdate(FUAFAnimGraphUpdateContext& Context) override;

#if UAF_TRACE_ENABLED
		UE_API virtual FString GetDebugName() const override;
		UE_API virtual UStruct* GetDebugStruct() const override;
#endif
		
	private:
		
		// Calls the function when the configured call site matches the supplied one
		void CallFunctionForMatchingSite(FUAFAnimGraphUpdateContext& Context, EUAFCallFunctionSite InCallSite);

		// The shared data this node was built from.
		// Held by reference because a desc outlives every node instance it creates, and because copying
		// the function call would place its object references outside reflection and require GC registration.
		const FUAFCallFunctionNodeDesc& Desc;

		// Whether the missing script component warning has already been issued for this node instance
		bool bHasWarnedMissingScriptComponent = false;
	};
}

#if WITH_EDITORONLY_DATA
template<>
struct TStructOpsTypeTraits<UE::UAF::FUAFCallFunctionNodeDesc> : TStructOpsTypeTraitsBase2<UE::UAF::FUAFCallFunctionNodeDesc>
{
	enum
	{
		WithPostSerialize = true,
		WithImportTextItem = true,
	};
};
#endif

#undef UE_API
