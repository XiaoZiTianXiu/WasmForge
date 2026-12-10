// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "CQTest.h"
#include "UAFTestsUtilities.h"

#include "AnimNextTest.h"
#include "AnimNode/MotionMatchingNode.h"
#include "AnimNode/RigUnit_RunAnimNode_v2.h"
#include "Animation/AnimSequence.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "ControlRig.h"
#include "ControlRigAssetReference.h"
#include "ControlRigBlueprintFactory.h"
#include "ControlRigBlueprintLegacy.h"
#include "EdGraph/RigVMEdGraphNode.h"
#include "Misc/FeedbackContext.h"
#include "Misc/ScopeExit.h"
#include "Module/AnimNextModule.h"
#include "Module/AnimNextModuleFactory.h"
#include "Module/AnimNextModule_EditorData.h"
#include "ObjectTools.h"
#include "Param/ParamType.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodes/UAFControlRigNode.h"
#include "UAF/AnimNodes/UAFModifierTreeNode.h"
#include "UAF/AnimNodes/UAFScalePlayRateNode.h"
#include "UAF/AnimNodes/UAFSequencePlayerNode.h"
#include "UAF/AnimNodes/UAFUseExternalPoseNode.h"
#include "UncookedOnlyUtils.h"
#include "UObject/AssetRegistryTagsContext.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "Variables/AnimNextVariableReference.h"
#include "WorkspaceAssetRegistryInfo.h"

// The AnimNode pin of a Run Anim Node has no value widget and no sub-pins on the graph node, since it is edited in the details panel.
// The node subtitle is the only place on the graph that names the base node.
TEST_CLASS(FUAFRunAnimNodeSubTitleTests, "Animation.UAF.RunAnimNode.SubTitle")
{
	TStrongObjectPtr<UUAFSystem> System;
	URigVMController* Controller = nullptr;
	URigVMEdGraphNode* EdGraphNode = nullptr;
	URigVMUnitNode* ModelNode = nullptr;
	TStrongObjectPtr<UAnimSequence> FirstSequence;
	TArray<TStrongObjectPtr<UObject>> OutlinerAssets;

	BEFORE_EACH()
	{
		System.Reset(Cast<UUAFSystem>(
			UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSystemFactory>(GetTransientPackage()), UUAFSystem::StaticClass())));
		ASSERT_THAT(IsNotNull(System.Get()));

		UUAFSystem_EditorData* EditorData = Cast<UUAFSystem_EditorData>(UE::UAF::UncookedOnly::FUtils::GetEditorData(System.Get()));
		IRigVMClientHost* ClientHost = Cast<IRigVMClientHost>(EditorData);
		ASSERT_THAT(IsNotNull(ClientHost));

		URigVMGraph* RigVMGraph = ClientHost->GetControllerByName(TEXT("RigVMGraph"))->GetGraph();
		UEdGraph* ParentGraph = Cast<UEdGraph>(ClientHost->GetEditorObjectForRigVMGraph(RigVMGraph));
		Controller = ClientHost->GetController(RigVMGraph);
		ASSERT_THAT(IsNotNull(Controller));

		TArray<UEdGraphPin*> FromPins;
		EdGraphNode = Cast<URigVMEdGraphNode>(UAFTestsUtilities::AddUnitNode(ParentGraph,
			FRigUnit_RunAnimNode_v2::StaticStruct()->GetPathName(), FromPins, FVector2f(200.0f, 0.0f)));
		ASSERT_THAT(IsNotNull(EdGraphNode));

		ModelNode = Cast<URigVMUnitNode>(EdGraphNode->GetModelNode());
		ASSERT_THAT(IsNotNull(ModelNode));

		FirstSequence.Reset(MakeTransientObject<UAnimSequence>(TEXT("UAFRunAnimNodeSubTitle_First")));
	}

	AFTER_EACH()
	{
		Controller = nullptr;
		EdGraphNode = nullptr;
		ModelNode = nullptr;
		FirstSequence.Reset();

		for (TStrongObjectPtr<UObject>& Asset : OutlinerAssets)
		{
			if (UObject* AssetToRelease = Asset.Get())
			{
				Asset.Reset();
				AssetToRelease->ClearFlags(RF_Standalone | RF_Public);
				AssetToRelease->MarkAsGarbage();
			}
		}
		OutlinerAssets.Reset();

		if (UUAFSystem* SystemToDelete = System.Get())
		{
			System.Reset();
			ObjectTools::DeleteSingleObject(SystemToDelete);
		}
		UE::UAF::Tests::FUtils::CleanupAfterTests();
	}

	// The base name stays readable in the asserts, and the unique suffix keeps NewObject from reusing an object of an earlier test.
	template<typename ObjectType>
	static ObjectType* MakeTransientObject(const TCHAR* InBaseName)
	{
		UPackage* Package = GetTransientPackage();
		return NewObject<ObjectType>(Package, MakeUniqueObjectName(Package, ObjectType::StaticClass(), FName(InBaseName)), RF_Transient);
	}

	static TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MakeSequencePlayer(UAnimSequence* InSequence)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Player;
		Player.InitializeAs<UE::UAF::FUAFSequencePlayerNodeDesc>();
		Player.GetMutable<UE::UAF::FUAFSequencePlayerNodeDesc>().Sequence = InSequence;
		return Player;
	}

	// The workspace outliner only lists a reference to an asset, and an object in the transient package is not one.
	// So each sequence made here is public and in a /Temp package of its own.
	UAnimSequence* MakeSequenceAsset(const TCHAR* InBaseName)
	{
		const FString PackageName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), FName(FString(TEXT("/Temp/")) + InBaseName)).ToString();
		UPackage* Package = CreatePackage(*PackageName);
		UAnimSequence* Sequence = NewObject<UAnimSequence>(Package, FName(InBaseName), RF_Public | RF_Standalone);
		OutlinerAssets.Emplace(Sequence);
		return Sequence;
	}

	// Returns the assets that the workspace outliner lists as references below the system, in export order.
	// Builds the exports the way UAnimNextAssetWorkspaceAssetUserData does for the asset registry tag.
	TArray<FSoftObjectPath> GetOutlinerAssetReferences() const
	{
		FWorkspaceOutlinerItemExports Exports;
		Exports.Exports.Add(FWorkspaceOutlinerItemExport(System->GetFName(), System.Get()));

		const UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(System.Get());
		FAssetRegistryTagsContextData ContextData(EditorData, EAssetRegistryTagsCaller::Uncategorized);
		UE::UAF::UncookedOnly::FUtils::GetAssetWorkspaceExports(EditorData, Exports, FAssetRegistryTagsContext(ContextData));

		TArray<FSoftObjectPath> ReferencedAssets;
		for (const FWorkspaceOutlinerItemExport& Export : Exports.Exports)
		{
			if (const FWorkspaceOutlinerAssetReferenceItemData* ReferenceData = Export.GetData().GetPtr<FWorkspaceOutlinerAssetReferenceItemData>())
			{
				ReferencedAssets.Add(ReferenceData->ReferredObjectPath);
			}
		}
		return ReferencedAssets;
	}

	// A Control Rig blueprint of the kind the Control Rig editor authors, in a unique /Temp package.
	static UControlRigBlueprint* MakeControlRigBlueprint(const TCHAR* InBaseName)
	{
		const FString PackageName = MakeUniqueObjectName(nullptr, UPackage::StaticClass(), FName(FString(TEXT("/Temp/")) + InBaseName)).ToString();
		UPackage* Package = CreatePackage(*PackageName);
		UControlRigBlueprintFactory* Factory = NewObject<UControlRigBlueprintFactory>();
		Factory->ParentClass = UControlRig::StaticClass();
		return Cast<UControlRigBlueprint>(Factory->FactoryCreateNew(UControlRigBlueprint::StaticClass(), Package, FName(InBaseName),
			RF_Public | RF_Standalone | RF_Transient, nullptr, GWarn));
	}

	// Sets the AnimNode pin default value to the exported text of a FUAFAnimNodeDescEx built from InBase and InModifiers.
	// The details panel sets the pin the same way.
	bool SetAnimNode(const TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>& InBase,
		const TArray<TInstancedStruct<UE::UAF::FUAFModifierAnimNodeDesc>>& InModifiers = {})
	{
		const UE::UAF::FUAFAnimNodeDescEx AnimNodeDescEx = UE::UAF::FUAFAnimNodeDescEx::Make(InBase, InModifiers);
		FString DefaultValue;
		UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DefaultValue, &AnimNodeDescEx, nullptr, nullptr, PPF_None, nullptr);
		return Controller->SetPinDefaultValue(GetAnimNodePinPath(), DefaultValue, true, true, false, false);
	}

	FString GetAnimNodePinPath() const
	{
		return ModelNode->GetName() + TEXT(".AnimNode");
	}

	FString GetFullTitle() const
	{
		return EdGraphNode->GetNodeTitle(ENodeTitleType::FullTitle).ToString();
	}

	// Checks that the AnimNode pin has no sub-pins, both in the model and on the graph node.
	void AssertAnimNodePinHasNoSubPins()
	{
		const URigVMPin* ModelPin = ModelNode->FindPin(TEXT("AnimNode"));
		ASSERT_THAT(IsNotNull(ModelPin));
		ASSERT_THAT(IsTrue(ModelPin->ShouldHideSubPins()));
		ASSERT_THAT(AreEqual(0, ModelPin->GetSubPins().Num()));

		const UEdGraphPin* GraphPin = EdGraphNode->FindPin(GetAnimNodePinPath());
		ASSERT_THAT(IsNotNull(GraphPin));
		ASSERT_THAT(AreEqual(0, GraphPin->SubPins.Num()));
	}

	// The AnimNode is edited in the details panel only, so its pin shows no sub-pins on the graph node.
	TEST_METHOD(NewNode_AnimNodePinHasNoSubPins)
	{
		AssertAnimNodePinHasNoSubPins();
	}

	TEST_METHOD(SettingTheAnimNode_AddsNoSubPins)
	{
		TArray<TInstancedStruct<UE::UAF::FUAFModifierAnimNodeDesc>> Modifiers;
		Modifiers.Emplace_GetRef().InitializeAs<UE::UAF::FUAFScalePlayRateNodeDesc>();
		ASSERT_THAT(IsTrue(SetAnimNode(MakeSequencePlayer(FirstSequence.Get()), Modifiers)));

		AssertAnimNodePinHasNoSubPins();
	}

	TEST_METHOD(NoAnimNode_HasNoSubTitle)
	{
		ASSERT_THAT(AreEqual(FString(), ModelNode->GetNodeSubTitle()));
		ASSERT_THAT(AreEqual(FRigUnit_RunAnimNode_v2::StaticStruct()->GetDisplayNameText().ToString(), GetFullTitle()));
	}

	TEST_METHOD(AssetBaseNode_SubTitleShowsTheAsset)
	{
		ASSERT_THAT(IsTrue(SetAnimNode(MakeSequencePlayer(FirstSequence.Get()))));

		ASSERT_THAT(AreEqual(FirstSequence->GetName(), ModelNode->GetNodeSubTitle()));
		ASSERT_THAT(IsTrue(GetFullTitle().EndsWith(TEXT("\n") + FirstSequence->GetName())));
	}

	TEST_METHOD(ChangingTheAsset_UpdatesTheNodeTitle)
	{
		TStrongObjectPtr<UAnimSequence> SecondSequence(MakeTransientObject<UAnimSequence>(TEXT("UAFRunAnimNodeSubTitle_Second")));

		ASSERT_THAT(IsTrue(SetAnimNode(MakeSequencePlayer(FirstSequence.Get()))));
		ASSERT_THAT(IsTrue(GetFullTitle().Contains(FirstSequence->GetName())));

		ASSERT_THAT(IsTrue(SetAnimNode(MakeSequencePlayer(SecondSequence.Get()))));
		const FString FullTitle = GetFullTitle();
		ASSERT_THAT(IsTrue(FullTitle.Contains(SecondSequence->GetName())));
		ASSERT_THAT(IsFalse(FullTitle.Contains(FirstSequence->GetName())));
	}

	TEST_METHOD(ResettingTheAnimNode_RemovesTheSubTitle)
	{
		ASSERT_THAT(IsTrue(SetAnimNode(MakeSequencePlayer(FirstSequence.Get()))));
		ASSERT_THAT(IsTrue(GetFullTitle().Contains(FirstSequence->GetName())));

		// The details panel resets the pin this way.
		ASSERT_THAT(IsTrue(Controller->ResetPinDefaultValue(GetAnimNodePinPath())));

		ASSERT_THAT(AreEqual(FString(), ModelNode->GetNodeSubTitle()));
		ASSERT_THAT(AreEqual(FRigUnit_RunAnimNode_v2::StaticStruct()->GetDisplayNameText().ToString(), GetFullTitle()));
	}

	TEST_METHOD(ModifiedAssetBaseNode_SubTitleShowsTheBaseAsset)
	{
		TArray<TInstancedStruct<UE::UAF::FUAFModifierAnimNodeDesc>> Modifiers;
		Modifiers.Emplace_GetRef().InitializeAs<UE::UAF::FUAFScalePlayRateNodeDesc>();
		ASSERT_THAT(IsTrue(SetAnimNode(MakeSequencePlayer(FirstSequence.Get()), Modifiers)));

		ASSERT_THAT(AreEqual(FirstSequence->GetName(), ModelNode->GetNodeSubTitle()));
	}

	// The baked node finds the modifier tree's own asset first, so this fails if the subtitle reads the baked node.
	TEST_METHOD(AssetModifierOverAssetBaseNode_SubTitleShowsTheBaseAsset)
	{
		TStrongObjectPtr<UE::UAF::UUAFAnimTree> ModifierTree(MakeTransientObject<UE::UAF::UUAFAnimTree>(TEXT("UAFRunAnimNodeSubTitle_ModifierTree")));

		TArray<TInstancedStruct<UE::UAF::FUAFModifierAnimNodeDesc>> Modifiers;
		Modifiers.Emplace_GetRef().InitializeAs<UE::UAF::FUAFModifierTreeNodeDesc>().AnimTree.SetConstantValue(ModifierTree.Get());
		ASSERT_THAT(IsTrue(SetAnimNode(MakeSequencePlayer(FirstSequence.Get()), Modifiers)));

		ASSERT_THAT(AreEqual(FirstSequence->GetName(), ModelNode->GetNodeSubTitle()));
	}

	TEST_METHOD(BaseNodeWithoutAsset_SubTitleShowsTheNodeType)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> ExternalPose;
		ExternalPose.InitializeAs<UE::UAF::FUAFUseExternalPoseNodeDesc>();
		ASSERT_THAT(IsTrue(SetAnimNode(ExternalPose)));

		ASSERT_THAT(AreEqual(UE::UAF::FUAFUseExternalPoseNodeDesc::StaticStruct()->GetDisplayNameText().ToString(), ModelNode->GetNodeSubTitle()));
	}

	TEST_METHOD(ModifiedBaseNodeWithoutAsset_SubTitleShowsTheBaseNodeType)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> ExternalPose;
		ExternalPose.InitializeAs<UE::UAF::FUAFUseExternalPoseNodeDesc>();
		TArray<TInstancedStruct<UE::UAF::FUAFModifierAnimNodeDesc>> Modifiers;
		Modifiers.Emplace_GetRef().InitializeAs<UE::UAF::FUAFScalePlayRateNodeDesc>();
		ASSERT_THAT(IsTrue(SetAnimNode(ExternalPose, Modifiers)));

		ASSERT_THAT(AreEqual(UE::UAF::FUAFUseExternalPoseNodeDesc::StaticStruct()->GetDisplayNameText().ToString(), ModelNode->GetNodeSubTitle()));
	}

	TEST_METHOD(AssetBaseNodeWithNoAssetSet_SubTitleShowsTheNodeType)
	{
		ASSERT_THAT(IsTrue(SetAnimNode(MakeSequencePlayer(nullptr))));

		ASSERT_THAT(AreEqual(UE::UAF::FUAFSequencePlayerNodeDesc::StaticStruct()->GetDisplayNameText().ToString(), ModelNode->GetNodeSubTitle()));
	}

	// A bound Databases input keeps its constant, but the details panel hides the asset selector, so the subtitle must not name the constant.
	TEST_METHOD(BoundMotionMatchingDatabases_SubTitleShowsTheNodeType)
	{
		TStrongObjectPtr<UPoseSearchDatabase> Database(MakeTransientObject<UPoseSearchDatabase>(TEXT("UAFRunAnimNodeSubTitle_Database")));

		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> MotionMatching;
		UE::UAF::FMotionMatchingNodeDesc& MotionMatchingDesc = MotionMatching.InitializeAs<UE::UAF::FMotionMatchingNodeDesc>();
		MotionMatchingDesc.Databases.SetConstantValue(TArray<TObjectPtr<UObject>>{ Database.Get() });
		const FAnimNextParamType ObjectArray(EPropertyBagPropertyType::Object, EPropertyBagContainerType::Array, UObject::StaticClass());
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(System.Get(), ObjectArray, TEXT("BoundDatabases"))));
		FUAFPropertyBinding Binding;
		Binding.SourceVariable = FAnimNextVariableReference::FromName("BoundDatabases", System.Get());
		MotionMatchingDesc.Databases.SetBinding(Binding);
		ASSERT_THAT(IsTrue(SetAnimNode(MotionMatching)));

		ASSERT_THAT(AreEqual(UE::UAF::FMotionMatchingNodeDesc::StaticStruct()->GetDisplayNameText().ToString(), ModelNode->GetNodeSubTitle()));
		ASSERT_THAT(IsFalse(GetFullTitle().Contains(Database->GetName())));
	}

	TEST_METHOD(ControlRigBaseNode_SubTitleShowsTheAssetName)
	{
		UControlRigBlueprint* RigBlueprint = MakeControlRigBlueprint(TEXT("CR_UAFRunAnimNodeSubTitle"));
		ASSERT_THAT(IsNotNull(RigBlueprint));
		ON_SCOPE_EXIT
		{
			RigBlueprint->ClearFlags(RF_Standalone | RF_Public);
			RigBlueprint->MarkAsGarbage();
		};
		ASSERT_THAT(IsNotNull(RigBlueprint->GeneratedClass.Get()));

		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> RigNode;
		RigNode.InitializeAs<UE::UAF::FUAFControlRigDesc>().SetControlRigReference(
			FControlRigAssetStrongReference(TSubclassOf<UControlRig>(RigBlueprint->GeneratedClass)));
		ASSERT_THAT(IsTrue(SetAnimNode(RigNode)));

		ASSERT_THAT(AreEqual(RigBlueprint->GetName(), ModelNode->GetNodeSubTitle()));
	}

	// The workspace outliner lists the assets that the AnimNode references under the system.
	// The AnimNode pin has no sub-pins, so the outliner exports must find those assets in the value of the pin.
	TEST_METHOD(NoAnimNode_OutlinerListsNoAsset)
	{
		ASSERT_THAT(AreEqual(0, GetOutlinerAssetReferences().Num()));
	}

	TEST_METHOD(AssetBaseNode_OutlinerListsTheAsset)
	{
		UAnimSequence* Sequence = MakeSequenceAsset(TEXT("UAFRunAnimNodeOutliner_Base"));
		ASSERT_THAT(IsTrue(SetAnimNode(MakeSequencePlayer(Sequence))));

		const TArray<FSoftObjectPath> ReferencedAssets = GetOutlinerAssetReferences();
		ASSERT_THAT(AreEqual(1, ReferencedAssets.Num()));
		ASSERT_THAT(AreEqual(FSoftObjectPath(Sequence), ReferencedAssets[0]));

		AssertAnimNodePinHasNoSubPins();
	}

	TEST_METHOD(ModifiedAssetBaseNode_OutlinerListsTheBaseAsset)
	{
		UAnimSequence* Sequence = MakeSequenceAsset(TEXT("UAFRunAnimNodeOutliner_Modified"));
		TArray<TInstancedStruct<UE::UAF::FUAFModifierAnimNodeDesc>> Modifiers;
		Modifiers.Emplace_GetRef().InitializeAs<UE::UAF::FUAFScalePlayRateNodeDesc>();
		ASSERT_THAT(IsTrue(SetAnimNode(MakeSequencePlayer(Sequence), Modifiers)));

		const TArray<FSoftObjectPath> ReferencedAssets = GetOutlinerAssetReferences();
		ASSERT_THAT(AreEqual(1, ReferencedAssets.Num()));
		ASSERT_THAT(AreEqual(FSoftObjectPath(Sequence), ReferencedAssets[0]));
	}

	TEST_METHOD(ChangingTheAsset_OutlinerListsOnlyTheNewAsset)
	{
		UAnimSequence* PreviousSequence = MakeSequenceAsset(TEXT("UAFRunAnimNodeOutliner_Previous"));
		UAnimSequence* NewSequence = MakeSequenceAsset(TEXT("UAFRunAnimNodeOutliner_New"));

		ASSERT_THAT(IsTrue(SetAnimNode(MakeSequencePlayer(PreviousSequence))));
		ASSERT_THAT(IsTrue(SetAnimNode(MakeSequencePlayer(NewSequence))));

		const TArray<FSoftObjectPath> ReferencedAssets = GetOutlinerAssetReferences();
		ASSERT_THAT(AreEqual(1, ReferencedAssets.Num()));
		ASSERT_THAT(AreEqual(FSoftObjectPath(NewSequence), ReferencedAssets[0]));
	}

	TEST_METHOD(BaseNodeWithoutAsset_OutlinerListsNoAsset)
	{
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> ExternalPose;
		ExternalPose.InitializeAs<UE::UAF::FUAFUseExternalPoseNodeDesc>();
		ASSERT_THAT(IsTrue(SetAnimNode(ExternalPose)));

		ASSERT_THAT(AreEqual(0, GetOutlinerAssetReferences().Num()));
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
