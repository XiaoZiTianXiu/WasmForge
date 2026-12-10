// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAF/AnimNodes/UAFCallFunctionNode.h"

#include "AnimNextAnimGraphStats.h"
#include "EngineLogs.h"
#include "Script/UAFScriptComponent.h"
#include "UAF/AnimNodeCore/UAFAnimNodeUpdate.h"
#include "UAFAssetInstance.h"
#include "UAF/AnimNodes/UAFNullPoseNode.h"
#include "UObject/PropertyPortFlags.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(UAFCallFunctionNode)

namespace UE::UAF
{
	namespace Private
	{
		// Returns the nearest script component that can dispatch the call, or nullptr when none is reachable.
		// A referenced graph pushes its own variables owner, and that owner need not host a script component,
		// so walk up the host chain. The nearest host wins: it keeps the dispatch in the closest variable
		// scope. The last link of the chain is the root module instance.
		static FUAFScriptComponent* FindCallFunctionScriptComponent(FUAFAssetInstance* VariablesOwner)
		{
			for (FUAFAssetInstance* Instance = VariablesOwner; Instance != nullptr; Instance = Instance->GetHost())
			{
				if (FUAFScriptComponent* ScriptComponent = Instance->TryGetComponent<FUAFScriptComponent>())
				{
					return ScriptComponent;
				}
			}

			return nullptr;
		}
		
		// Returns false when no script component is reachable to dispatch the call.
		// The call itself is fire and forget: it reports its own failures, which don't change the result.
		static bool CallFunction(FUAFAnimGraphUpdateContext& Context, const FUAFFunctionCall& FunctionCall, bool bEnableWarnings)
		{
			SCOPE_CYCLE_COUNTER(STAT_AnimNext_CallFunction);

			FUAFAssetInstance* VariablesOwner = Context.GetVariablesOwner();
			FUAFScriptComponent* ScriptComponent = Private::FindCallFunctionScriptComponent(VariablesOwner);
			if (ScriptComponent == nullptr)
			{
				// PreUpdate and PostUpdate run every frame, so warn once rather than once per frame
				if (bEnableWarnings)
				{
					UE_LOGF(LogAnimation, Warning, "FUAFCallFunctionNode: no script component is reachable to dispatch '%ls'.", *FunctionCall.GetDebugName());
				}
				return false;
			}

			// Fire and forget: the arguments are read from the variables owner, and no return value is consumed
			FunctionCall.Call(*VariablesOwner, *ScriptComponent, {});
			return true;
		}
	}

	FUAFCallFunctionNode::FUAFCallFunctionNode(FUAFAnimGraphUpdateContext& Context, const FUAFCallFunctionNodeDesc& InDesc, const FUAFAnimNodePtr& Child)
		: FUAFModifierAnimNode(Context)
		, Desc(InDesc)
	{
		InitializeAs<FUAFCallFunctionNode>(Context);
		InitializeModifier(Context, InDesc, Child);
	}

	void FUAFCallFunctionNode::PreUpdate(FUAFAnimGraphUpdateContext& Context)
	{

		CallFunctionForMatchingSite(Context, EUAFCallFunctionSite::PreUpdate);
	}

	void FUAFCallFunctionNode::PostUpdate(FUAFAnimGraphUpdateContext& Context)
	{
		CallFunctionForMatchingSite(Context, EUAFCallFunctionSite::PostUpdate);
	}

	void FUAFCallFunctionNode::CallFunctionForMatchingSite(FUAFAnimGraphUpdateContext& Context, EUAFCallFunctionSite InCallSite)
	{
		if (Desc.CallSite != InCallSite || Desc.FunctionCall.IsNone())
		{
			return;
		}
		
		const bool bFoundScriptComponent = Private::CallFunction(Context, Desc.FunctionCall, !bHasWarnedMissingScriptComponent);
		
		// Warn once while no script component is reachable, rather than on every update.
		bHasWarnedMissingScriptComponent = !bFoundScriptComponent;
	}



#if UAF_TRACE_ENABLED

	FString FUAFCallFunctionNode::GetDebugName() const
	{
		static const FString Name(TEXT("Call RigVM Function"));
		return Name;
	}

	UStruct* FUAFCallFunctionNode::GetDebugStruct() const
	{
		return FUAFCallFunctionNodeDesc::StaticStruct();
	}
#endif

	FUAFAnimNodePtr FUAFCallFunctionNodeDesc::CreateInstance(FUAFAnimGraphUpdateContext& Context) const
	{
		if (CallSite == EUAFCallFunctionSite::OnCreate)
		{
			if (!FunctionCall.IsNone())
			{
				Private::CallFunction(Context, FunctionCall, true);
			}

			// The call is already done, so the branch collapses onto its input rather than keeping
			// a pass-through node alive to be updated every frame
			return Input.IsValid() ? Input->CreateInstance(Context) : MakeAnimNode<FUAFNullPoseNode>(Context);
		}

		return MakeAnimNode<FUAFCallFunctionNode>(Context, *this);
	}

#if WITH_EDITORONLY_DATA
	void FUAFCallFunctionNodeDesc::PostSerialize(const FArchive& Ar)
	{
		if (Ar.IsLoading())
		{
			UpgradeDeprecatedFunction();
		}
	}

	bool FUAFCallFunctionNodeDesc::ImportTextItem(const TCHAR*& Buffer, int32 PortFlags, UObject* Parent, FOutputDevice* ErrorText)
	{
		// Skip the native callback to avoid recursion.
		const TCHAR* Result = StaticStruct()->ImportText(Buffer, this, Parent, PortFlags | PPF_UseDeprecatedProperties, ErrorText, StaticStruct()->GetName(), /*bAllowNativeOverride*/ false);
		if (Result == nullptr)
		{
			return false;
		}

		Buffer = Result;
		UpgradeDeprecatedFunction();
		return true;
	}

	void FUAFCallFunctionNodeDesc::UpgradeDeprecatedFunction()
	{
		if (!FunctionReference_DEPRECATED.IsNone())
		{
			FunctionCall = FUAFFunctionCall(FunctionReference_DEPRECATED);
			FunctionReference_DEPRECATED.Reset();
		}
	}
#endif
}
