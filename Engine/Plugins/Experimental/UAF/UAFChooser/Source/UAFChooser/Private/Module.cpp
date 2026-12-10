// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include <UAF/AnimNodeCore/UAFAnimNodeFactory.h>
#include <UAF/AnimNodeCore/UAFGraphFactoryAssetAnimNodeFactory.h>

#include "CoreMinimal.h"
#include "Module/AnimNextModule.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "RigVMCore/RigVMRegistry.h"
#include "Chooser.h"
#include "ProxyTable.h"
#include "Factory/AnimGraphFactory.h"
#include "Factory/AnimNextFactoryParams.h"
#include "Factory/SystemFactory.h"
#include "Injection/InjectionSiteTrait.h"
#include "Native/UAFSimplePrePhysicsGraphComponent.h"
#include "UAFAnimChooser.h"
#include "ChooserPlayerTraitData.h"
#include "ProxyTable.h"
#include "UAFGraphFactoryAsset_Chooser.h"
#include "AnimNode/UAFChooserPlayerNode.h"
#include "Traits/BlendSmoother.h"
#include "Traits/BlendStackTrait.h"
#include "UAF/UAFAssetFactory.h"
#include "IChooserParameterRandomize.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescContainer.h"

namespace UE::UAF::Chooser
{

class FModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		static TPair<UClass*, FRigVMRegistry::ERegisterObjectOperation> const AllowedObjectTypes[] =
		{
			{ UChooserTable::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::Class },
			{ UUAFAnimChooserTable::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::Class },
			{ UProxyTable::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::Class },
			{ UProxyAsset::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::Class },
		};

		static UScriptStruct* const AllowedStructTypes[] =
		{
			FChooserRandomizationContext::StaticStruct(),
		};

		FRigVMRegistry::Get().RegisterObjectTypes(AllowedObjectTypes);
		FRigVMRegistry::Get().RegisterStructTypes(AllowedStructTypes);

		{
			// Register Chooser Player factory
			FAnimNextFactoryParams Params;
			Params.AddTraitStruct<FAnimNextBlendStackCoreTraitSharedData>(ETraitVariableMapping::None, 0);
			Params.AddTraitStruct<FAnimNextBlendSmootherCoreTraitSharedData>(ETraitVariableMapping::None, 0);
			Params.AddTraitStruct<FChooserPlayerData>(ETraitVariableMapping::All, 0);

			FAnimGraphFactory::RegisterAsset<FUAFGraphFactoryAsset_Chooser>(
				MoveTemp(Params),
				[](const FUAFGraphFactoryAsset_Chooser& AssetData, FAnimNextFactoryParams& InOutParams)
				{
					ensure(InOutParams.AccessTraitStruct<FChooserPlayerData>(0, [&AssetData, &InOutParams](FChooserPlayerData& InStruct)
					{
						InStruct.SetChooser(AssetData.ChooserTable);
						InStruct.SetEvaluationFrequency(AssetData.EvaluationFrequency);
					}));
				});
		}

		{
			// Register with asset factory
			ChooserTableClassPath = FAssetDataFactory::RegisterAsset<FUAFGraphFactoryAsset_Chooser, UUAFAnimChooserTable>(
				[](const UUAFAnimChooserTable* ChooserTable)
			{
				return FUAFGraphFactoryAsset_Chooser(ChooserTable);
			});
		}

		{
			// The system factory matches recipes by exact struct, so the graph factory registration above is not enough
			FUAFSystemFactoryParams Params;
			Params.AddComponent<FUAFSimplePrePhysicsGraphComponent>();
			Params.AddPublicVariablesStruct<FInjectionSiteTraitData>();
			Params.AddPublicVariablesStruct<FChooserPlayerData>();

			FSystemFactory::RegisterAsset<FUAFGraphFactoryAsset_Chooser>(
				MoveTemp(Params),
				[](const FUAFGraphFactoryAsset_Chooser& AssetData, FUAFSystemFactoryParams& InOutParams)
				{
					ensure(InOutParams.AccessVariablesStruct<FInjectionSiteTraitData>([&AssetData](FInjectionSiteTraitData& InStruct)
					{
						InStruct.Graph.Asset = AssetData.ChooserTable;
					}));

					ensure(InOutParams.AccessVariablesStruct<FChooserPlayerData>([&AssetData](FChooserPlayerData& InStruct)
					{
						InStruct.SetChooser(AssetData.ChooserTable);
						InStruct.SetEvaluationFrequency(AssetData.EvaluationFrequency);
					}));
				});
		}

		FUAFAnimNodeFactory::RegisterAsset(UUAFAnimChooserTable::StaticClass(), [](UObject* Object, FUAFAnimGraphUpdateContext& Context)
			{
				if (UUAFAnimChooserTable* Chooser = CastChecked<UUAFAnimChooserTable>(Object))
				{
					FUAFChooserPlayerNodeDesc Desc;
					Desc.Chooser = Chooser;
					return MakeAnimNodeWithDesc<FUAFChooserPlayerNode>(Context, Desc);
				}
				return FUAFAnimNodePtr();
			});

		ChooserStructPath = FUAFGraphFactoryAssetAnimNodeFactory::RegisterStruct(FUAFGraphFactoryAsset_Chooser::StaticStruct(), [](TConstStructView<FUAFGraphFactoryAsset> Struct, FUAFAnimGraphUpdateContext& Context)
			{
				const FUAFGraphFactoryAsset_Chooser& ChooserData = Struct.Get<FUAFGraphFactoryAsset_Chooser>();
				if (ChooserData.ChooserTable)
				{
					FUAFChooserPlayerNodeDesc Desc;
					Desc.Chooser = const_cast<UUAFAnimChooserTable*>(ChooserData.ChooserTable.Get());
					Desc.EvaluationFrequency = ChooserData.EvaluationFrequency;
					return MakeAnimNodeWithDesc<FUAFChooserPlayerNode>(Context, Desc);
				}
				return FUAFAnimNodePtr();
			});
	}

	virtual void ShutdownModule() override
	{
		FAssetDataFactory::UnregisterAsset(ChooserTableClassPath);
		
		FUAFAnimNodeFactory::UnregisterAsset(ChooserTableClassPath);
		FUAFGraphFactoryAssetAnimNodeFactory::UnregisterStruct(ChooserStructPath);

		if (UObjectInitialized())
		{
			FSystemFactory::UnregisterAsset<FUAFGraphFactoryAsset_Chooser>();
		}
	}

	FTopLevelAssetPath ChooserTableClassPath;
	FTopLevelAssetPath ChooserStructPath;
};

}

IMPLEMENT_MODULE(UE::UAF::Chooser::FModule, UAFChooser)
