// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Notify/RigUnit_HandleNotifyEvents.h"

#include "Module/AnimNextModuleInstance.h"
#include "Module/UAFNotifyDispatcherComponent.h"
#include "Notify/RigVMTrait_UAFNotifyParameters.h"
#include "RigVMCore/RigVMTraitScope.h"
#include "Script/UAFAssetContextData.h"
#include "UAFAssetInstance.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RigUnit_HandleNotifyEvents)

namespace UE::UAF::Notify::Private
{
	static const FUAFNotifyPayload* GetPayloadFromContext(const FAnimNextExecuteContext& InExecuteContext)
	{
		const FUAFAssetContextData& AssetContext = InExecuteContext.GetContextData<FUAFAssetContextData>();
		FAnimNextModuleInstance* ModuleInstance = AssetContext.GetInstance().GetRootInstance();
		if (ModuleInstance == nullptr)
		{
			return nullptr;
		}

		const FUAFNotifyDispatcherComponent* Dispatcher = ModuleInstance->TryGetComponent<FUAFNotifyDispatcherComponent>();
		return Dispatcher ? Dispatcher->CurrentPayload : nullptr;
	}

	static void PopulatePayloadAndParameters(const FAnimNextExecuteContext& InExecuteContext, FUAFNotifyPayload& OutPayload)
	{
		// Populate notify payload
		const FUAFNotifyPayload* SourcePayload = GetPayloadFromContext(InExecuteContext);
		if (SourcePayload == nullptr)
		{
			return;
		}
		OutPayload = *SourcePayload;

		// Populate per-notify class parameter trait pins
		if (SourcePayload->GetNotifyInstance() == nullptr)
		{
			return;
		}
		for (const FRigVMTraitScope& TraitScope : InExecuteContext.GetTraits())
		{
			if (const FRigVMTrait_UAFNotifyParameters* Trait = TraitScope.GetTrait<FRigVMTrait_UAFNotifyParameters>())
			{
				Trait->PopulateOutputs(TraitScope, SourcePayload->GetNotifyInstance());
			}
		}
	}
}

FRigUnit_HandleNotify_Execute()
{
	UE::UAF::Notify::Private::PopulatePayloadAndParameters(ExecuteContext, Payload);
}

FRigUnit_HandleNotifyBegin_Execute()
{
	UE::UAF::Notify::Private::PopulatePayloadAndParameters(ExecuteContext, Payload);
}

FRigUnit_HandleNotifyTick_Execute()
{
	UE::UAF::Notify::Private::PopulatePayloadAndParameters(ExecuteContext, Payload);
}

FRigUnit_HandleNotifyEnd_Execute()
{
	UE::UAF::Notify::Private::PopulatePayloadAndParameters(ExecuteContext, Payload);
}
