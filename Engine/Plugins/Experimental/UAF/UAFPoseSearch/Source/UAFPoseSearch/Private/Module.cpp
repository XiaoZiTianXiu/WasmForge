// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AlphaBlend.h"
#include "Animation/TrajectoryTypes.h"
#include "AnimNextInteractionIslandDependency.h"
#include "AnimNode/MotionMatchingNode.h"
#include "CoreMinimal.h"
#include "Features/IModularFeatures.h"
#include "Module/AnimNextModule.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchInteractionAsset.h"
#include "PoseSearch/PoseSearchInteractionLibrary.h"
#include "PoseSearch/PoseSearchSchema.h"
#include "PoseSearchInteractionAlignment.h"
#include "PoseSearchSteerAlongTrajectory.h"
#include "RigVMCore/RigVMRegistry.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescContainer.h"
#include "UAF/AnimNodeCore/UAFAnimNodeFactory.h"

namespace UE::UAF::PoseSearch
{

class FModule : public IModuleInterface
{
public:
	virtual void StartupModule() override
	{
		static TPair<UClass*, FRigVMRegistry::ERegisterObjectOperation> const AllowedObjectTypes[] =
		{
			{ UPoseSearchDatabase::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::Class },
			{ UPoseSearchSchema::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::Class },
			{ UPoseSearchInteractionAsset::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::Class },
			{ UMultiAnimAsset::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::Class }
		};

		static UScriptStruct* const AllowedStructTypes[] =
		{
			FTransformTrajectorySample::StaticStruct(),
			FTransformTrajectory::StaticStruct(),
			FPoseSearchBlueprintResult::StaticStruct(),
			FAlphaBlendArgs::StaticStruct(),
			FPoseSearchInteractionAssetItem::StaticStruct(),
			FPoseSearchInteractionAvailability::StaticStruct(),
			FPoseHistoryReference::StaticStruct(),
			FPoseSearchHistory::StaticStruct(),
			FPoseSearchEvent::StaticStruct(),
		};

		FRigVMRegistry& RigVMRegistry = FRigVMRegistry::Get();
		RigVMRegistry.RegisterObjectTypes(AllowedObjectTypes);
		RigVMRegistry.RegisterStructTypes(AllowedStructTypes);

		IModularFeatures::Get().RegisterModularFeature(UE::PoseSearch::IInteractionIslandDependency::FeatureName, &UE::PoseSearch::FAnimNextInteractionIslandDependency::ModularFeature);

		UE::UAF::FEvaluationNotifiesTrait::RegisterEvaluationHandler(UNotifyState_PoseSearchInteractionAlignment::StaticClass(), FEvaluationNotify_PoseSearchInteractionAlignment::StaticStruct());
		UE::UAF::FEvaluationNotifiesTrait::RegisterEvaluationHandler(UNotifyState_PoseSearchSteerAlongTrajectory::StaticClass(), FEvaluationNotify_PoseSearchSteerAlongTrajectory::StaticStruct());

		DatabaseClassPath = FUAFAnimNodeFactory::RegisterAsset(UPoseSearchDatabase::StaticClass(),
			[](UObject* Object, FUAFAnimGraphUpdateContext& Context)
				{
					UPoseSearchDatabase* Database = CastChecked<UPoseSearchDatabase>(Object);
					FMotionMatchingNodeDesc Desc;
					Desc.Databases.SetConstantValue(TArray<TObjectPtr<UObject>>{ Database });
					return MakeAnimNodeWithDesc<FMotionMatchingNode>(Context, Desc);
				});
	}

	virtual void ShutdownModule() override
	{
		FUAFAnimNodeFactory::UnregisterAsset(DatabaseClassPath);

		UE::UAF::FEvaluationNotifiesTrait::UnregisterEvaluationHandler(UNotifyState_PoseSearchSteerAlongTrajectory::StaticClass());
		UE::UAF::FEvaluationNotifiesTrait::UnregisterEvaluationHandler(UNotifyState_PoseSearchInteractionAlignment::StaticClass());

		IModularFeatures::Get().UnregisterModularFeature(UE::PoseSearch::IInteractionIslandDependency::FeatureName, &UE::PoseSearch::FAnimNextInteractionIslandDependency::ModularFeature);
	}

private:
	FTopLevelAssetPath DatabaseClassPath;
};

}

IMPLEMENT_MODULE(UE::UAF::PoseSearch::FModule, UAFPoseSearch)
