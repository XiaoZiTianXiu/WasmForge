// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimComposite.h"
#include "Asset/UAFAnimGraphAssetData.h"
#include "Modules/ModuleInterface.h"
#include "Modules/ModuleManager.h"
#include "RigVMCore/RigVMRegistry.h"
#include "UAF/UAFAssetData.h"

#include "UAF/UAFAssetFactory.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescChildEntries.h"
#include "UAF/AnimNodeCore/UAFAnimNodeFactory.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodes/UAFAnimNodeDescAsset.h"
#include "UAF/AnimNodes/UAFAnimNodeDescAssetNode.h"
#include "UAF/AnimNodes/UAFAnimTreeNode.h"
#include "UAF/AnimNodeCore/UAFGraphFactoryAssetAnimNodeFactory.h"
#include "UAF/AnimNodes/IUAFAnimNodeTimeline.h"
#include "UAF/AnimNodes/UAFOverrideAssetRequest.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimNodes/UAFCompositePlayerNode.h"
#include "AnimNode/UAFRunAnimNodeComponent.h"
#include "Factory/SystemFactory.h"
#include "Factory/UAFSystemFactoryParams.h"

namespace UE::UAF::AnimNode
{

class FModule : public IModuleInterface
{
public:

	virtual void StartupModule() override
	{
#if WITH_EDITORONLY_DATA
		// Build the child entry cache here, on the game thread. A descriptor reaches it from the async
		// loading thread when it converts old content, and creating it there would register its reload and
		// garbage collection delegates off the game thread
		InitChildNodeEntries();
#endif

		static TPair<UClass*, FRigVMRegistry::ERegisterObjectOperation> const AllowedObjectTypes[] =
		{
			{ UUAFAnimTree::StaticClass(), FRigVMRegistry::ERegisterObjectOperation::Class }
		};

		FRigVMRegistry::Get().RegisterObjectTypes(AllowedObjectTypes);
		
		static UScriptStruct* const AllowedStructTypes[] =
		{
			FUAFAnimNodeTimelineState::StaticStruct(),
			FPhaseValue::StaticStruct(),
			FUAFOverrideAssetRequest::StaticStruct()
		};

		FRigVMRegistry::Get().RegisterStructTypes(AllowedStructTypes);

		SequencePath = FUAFAnimNodeFactory::RegisterAsset(UAnimSequence::StaticClass(),
			[](UObject* Object, FUAFAnimGraphUpdateContext& Context)
				{
					UAnimSequence* Sequence = CastChecked<UAnimSequence>(Object);
					return MakeAnimNode<FUAFSequencePlayerNode>(Context, Sequence);
				});
		
		CompositePath = FUAFAnimNodeFactory::RegisterAsset(UAnimComposite::StaticClass(),
			[](UObject* Object, FUAFAnimGraphUpdateContext& Context)
				{
					return MakeAnimNode<FUAFCompositePlayerNode>(Context, CastChecked<UAnimComposite>(Object));
				});

		SequenceStructPath = FUAFGraphFactoryAssetAnimNodeFactory::RegisterStruct(FUAFGraphFactoryAsset_Animation::StaticStruct() ,
			[](TConstStructView<FUAFGraphFactoryAsset> Struct, FUAFAnimGraphUpdateContext& Context)
				{
					const FUAFGraphFactoryAsset_Animation& Animation = Struct.Get<FUAFGraphFactoryAsset_Animation>();
					return MakeAnimNode<FUAFSequencePlayerNode>(Context, Animation.AnimationSequence, Animation.LoopMode);
				});
		
		UAFAnimTreePath = FUAFAnimNodeFactory::RegisterAsset(UUAFAnimTree::StaticClass(),
			[](UObject* Object, FUAFAnimGraphUpdateContext& Context)
				{
					UUAFAnimTree* Asset = CastChecked<UUAFAnimTree>(Object);
					return MakeAnimNode<FUAFAnimTreeNode>(Context, Asset);
				});

		AnimNodeDescAssetPath = FUAFAnimNodeFactory::RegisterAsset(UUAFAnimNodeDescAsset::StaticClass(),
			[](UObject* Object, FUAFAnimGraphUpdateContext& Context)
				{
					const UUAFAnimNodeDescAsset* Asset = CastChecked<UUAFAnimNodeDescAsset>(Object);
					return MakeAnimNode<FUAFAnimNodeDescAssetNode>(Context, Asset);
				});

		// A system asset, not a graph one: an anim tree has no graph form, so a graph request must come back empty
		// The tree plays in an Anim Tree node, and an Anim Tree node gives the tree no input pose.
		// So only a standalone tree can play here.
		UAFAnimTreeAssetPath = FAssetDataFactory::RegisterAsset<FUAFSystemFactoryAsset_AnimNode, UUAFAnimTree>(
			TFunction<TInstancedStruct<FUAFSystemFactoryAsset_AnimNode>(const UUAFAnimTree*)>([](const UUAFAnimTree* AnimTree)
				{
					if (GetAnimTreePlayer(AnimTree->InputKind) != EUAFAnimTreePlayer::AnimTreeNode)
					{
						return TInstancedStruct<FUAFSystemFactoryAsset_AnimNode>();
					}

					TInstancedStruct<FUAFAnimNodeDesc> AnimTreeDesc;
					AnimTreeDesc.InitializeAs<FUAFAnimTreeNodeDesc>().AnimTree = const_cast<UUAFAnimTree*>(AnimTree);

					return TInstancedStruct<FUAFSystemFactoryAsset_AnimNode>::Make(FUAFAnimNodeDescEx::Make(AnimTreeDesc, {}));
				}),
			[](const FAssetData& AssetData)
				{
					return GetAnimTreePlayer(UUAFAnimTree::GetInputKind(AssetData)) == EUAFAnimTreePlayer::AnimTreeNode;
				});

		// Register a built-on-the-fly system that runs a single anim node and writes its pose to the system output
		// (used to realize modifier-stack entries as systems).
		{
			FUAFSystemFactoryParams Params;
			Params.AddComponent<FUAFRunAnimNodeComponent>();
			Params.AddPublicVariablesStruct<FUAFRunAnimNodeData>();

			FSystemFactory::RegisterAsset<FUAFSystemFactoryAsset_AnimNode>(
				MoveTemp(Params),
				[](const FUAFSystemFactoryAsset_AnimNode& AssetData, FUAFSystemFactoryParams& InOutParams)
				{
					ensure(InOutParams.AccessVariablesStruct<FUAFRunAnimNodeData>([&AssetData](FUAFRunAnimNodeData& InData)
					{
						InData.Node = AssetData.Node;
						InData.AttributeSet = AssetData.AttributeSet;
					}));
				});
		}
	}

	virtual void ShutdownModule() override
	{
		FAssetDataFactory::UnregisterAsset(UAFAnimTreeAssetPath);
		FUAFAnimNodeFactory::UnregisterAsset(AnimNodeDescAssetPath);
		FUAFAnimNodeFactory::UnregisterAsset(UAFAnimTreePath);
		FUAFAnimNodeFactory::UnregisterAsset(SequencePath);
		FUAFAnimNodeFactory::UnregisterAsset(CompositePath);
		FUAFGraphFactoryAssetAnimNodeFactory::UnregisterStruct(SequenceStructPath);
	}

private:
	FTopLevelAssetPath AnimNodeDescAssetPath;
	FTopLevelAssetPath UAFAnimTreePath;
	FTopLevelAssetPath UAFAnimTreeAssetPath;
	FTopLevelAssetPath SequencePath;
	FTopLevelAssetPath CompositePath;
	FTopLevelAssetPath SequenceStructPath;
	
};

}

IMPLEMENT_MODULE(UE::UAF::AnimNode::FModule, UAFAnimNode)
