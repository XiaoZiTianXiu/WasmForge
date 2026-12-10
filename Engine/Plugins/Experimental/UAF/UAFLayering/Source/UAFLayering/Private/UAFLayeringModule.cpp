// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UAFLayeringModule.h"

#include "AnimNodes/UAFLayerStackAnimNode.h"
#include "Factory/AnimNextFactoryParams.h"
#include "RigVMCore/RigVMRegistry.h"
#include "Traits/LayerDataProviderTraitData.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescContainer.h"
#include "UAF/AnimNodeCore/UAFAnimNodeFactory.h"
#include "UAFLayerStack.h"

#define LOCTEXT_NAMESPACE "FUAFLayeringModule"

void FUAFLayeringModule::StartupModule()
{
	static UScriptStruct* const AllowedStructTypes[] =
	{
		FUAFLayerProperties::StaticStruct(),
		FAnimNextFactoryParams::StaticStruct(),
	};
	
	FRigVMRegistry::Get().RegisterStructTypes(AllowedStructTypes);

	LayerStackClassPath = UE::UAF::FUAFAnimNodeFactory::RegisterAsset(UUAFLayerStack::StaticClass(),
		[](UObject* Object, UE::UAF::FUAFAnimGraphUpdateContext& Context) -> UE::UAF::FUAFAnimNodePtr
			{
				UUAFLayerStack* LayerStack = CastChecked<UUAFLayerStack>(Object);

				// A stack compiled for traits only carries no node config. Declining it lets the caller fall back
				// as it did before this registration existed, rather than reaching the descriptor, which logs an
				// error for it on every instantiation.
				if (!LayerStack->AnimNodeLayerConfig.BaseNodeDesc.IsValid())
				{
					return UE::UAF::FUAFAnimNodePtr();
				}

				UE::UAF::Layering::FUAFLayerStackNodeDesc Desc;
				Desc.LayerStack = LayerStack;

				return UE::UAF::MakeAnimNodeWithDesc<UE::UAF::Layering::FUAFLayerStackNode>(Context, Desc);
			});
}

void FUAFLayeringModule::ShutdownModule()
{
	if (LayerStackClassPath.IsValid())
	{
		UE::UAF::FUAFAnimNodeFactory::UnregisterAsset(LayerStackClassPath);
	}
}

#undef LOCTEXT_NAMESPACE
	
IMPLEMENT_MODULE(FUAFLayeringModule, UAFLayering)
