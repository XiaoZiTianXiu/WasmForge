// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "CQTest.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "AssetRegistry/AssetData.h"
#include "UAFAssetRegistryDataVersion.h"
#include "Graph/AnimNextAnimationGraph.h"
#include "Graph/AnimNextAnimationGraphFactory.h"
#include "AnimNextRigVMAssetEditorData.h"
#include "UncookedOnlyUtils.h"
#include "BindingPropertyUtils.h"
#include "StructUtils/InstancedStruct.h"
#include "BindableValue/UAFBindableTypes.h"
#include "BindableValue/UAFPropertyBinding.h"
#include "Variables/AnimNextVariableReference.h"
#include "Variables/AnimNextSoftVariableReference.h"
#include "Variables/AnimNextSharedVariables.h"
#include "Variables/AnimNextSharedVariablesFactory.h"
#include "Entries/AnimNextVariableEntry.h"
#include "IAnimNextRigVMExportInterface.h"
#include "AnimNextSharedVariableNode.h"
#include "RigVMModel/RigVMClient.h"
#include "RigVMModel/RigVMController.h"
#include "RigVMModel/RigVMGraph.h"
#include "RigVMModel/RigVMPin.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodes/UAFBlendByBoolNode.h"
#include "AnimNextStateTree.h"
#include "AnimNextStateTreeFactory.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "StateTreeState.h"
#include "UAFLayerStack.h"
#include "UAFLayerStack_EditorData.h"
#include "UAFLayerStackFactory.h"
#include "Layers/UAFLayer.h"

// Round-trip coverage for FUtils::ReplaceVariableReferences, pinning behaviour before the
// planned dedupe refactor of the internal node-replacement path. Covers the node-removal
// path and the bindable-binding rewrite (the capability this CL adds).
TEST_CLASS(FVariableReferenceReplaceTests, "Animation.UAF.Functional")
{
	UUAFAnimGraph* AnimGraph = nullptr;
	UAssetEditorSubsystem* AssetEditorSubsystem = nullptr;
	UUAFRigVMAssetEditorData* EditorData = nullptr;
	URigVMController* Controller = nullptr;
	URigVMGraph* ControllerGraph = nullptr;
	UEdGraph* ParentGraph = nullptr;
	UAnimNextVariableEntry* VariableEntry = nullptr;
	UUAFSharedVariables* SharedVariablesAsset = nullptr;
	UUAFSharedVariables* SharedVariablesAssetB = nullptr;
	UAnimNextStateTree* StateTreeAsset = nullptr;
	UUAFRigVMAssetEditorData* StateTreeEditorData = nullptr;
	UStateTreeState* StateTreeRootState = nullptr;
	UUAFLayerStack* LayerStackAsset = nullptr;
	UUAFRigVMAssetEditorData* LayerStackEditorData = nullptr;
	UUAFLayer* TestLayer = nullptr;
	FString RunAnimNodeName;

	const FString GetVariableNodeName = TEXT("VariableNode");
	const FString SetVariableNodeName = TEXT("VariableNode_1");

	// These tests create trait-based content.
	// a.UAF.AnimGraph.HideTraitNodes blocks trait-based content by default.
	TOptional<UE::UAF::UncookedOnly::FScopedHideTraitNodesOverride> AllowTraitNodes;

	BEFORE_EACH()
	{
		AllowTraitNodes.Emplace(false);
		AssetEditorSubsystem = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
		ASSERT_THAT(IsNotNull(AssetEditorSubsystem));
	}

	AFTER_EACH()
	{
		AllowTraitNodes.Reset();
	}

	// Replacing an internal variable reference with None removes the variable nodes that reference it.
	TEST_METHOD(ReplaceWithNone_RemovesInternalVariableNodes)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext Animation Graph"), [&]()
			{
				CreateGraph();
			})
			.Then(TEXT("Add a bool variable and get/set nodes referencing it"), [&]()
			{
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(AnimGraph, FAnimNextParamType::GetType<bool>(), TEXT("VarA"), TEXT("false"))));

				TArray<UEdGraphPin*> FromPins;
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariableNode(ParentGraph, AnimGraph, TEXT("VarA"), FAnimNextParamType::GetType<bool>(), FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Get, FromPins, FVector2f(-250.0f, 0.0f))));
				FromPins.Reset();
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariableNode(ParentGraph, AnimGraph, TEXT("VarA"), FAnimNextParamType::GetType<bool>(), FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Set, FromPins, FVector2f(-250.0f, 120.0f))));

				ASSERT_THAT(IsNotNull(ControllerGraph->FindNodeByName(FName(GetVariableNodeName))));
				ASSERT_THAT(IsNotNull(ControllerGraph->FindNodeByName(FName(SetVariableNodeName))));
			})
			.Then(TEXT("Replace VarA with None"), [&]()
			{
				const FAnimNextSoftVariableReference Find = FAnimNextSoftVariableReference::FromName(TEXT("VarA"), FSoftObjectPath(AnimGraph));
				UE::UAF::UncookedOnly::FUtils::ReplaceVariableReferences(EditorData, Find, FAnimNextSoftVariableReference());
			})
			.Then(TEXT("Both variable nodes are removed"), [&]()
			{
				ASSERT_THAT(IsNull(ControllerGraph->FindNodeByName(FName(GetVariableNodeName))));
				ASSERT_THAT(IsNull(ControllerGraph->FindNodeByName(FName(SetVariableNodeName))));
			});
	}

	// Renaming a variable rewrites every node that references it (internal same-variable rename path).
	TEST_METHOD(RenameVariable_UpdatesReferencingNodes)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext Animation Graph"), [&]()
			{
				CreateGraph();
			})
			.Then(TEXT("Add a private bool variable and get/set nodes"), [&]()
			{
				VariableEntry = UAFTestsUtilities::AddVariable(AnimGraph, FAnimNextParamType::GetType<bool>(), TEXT("VarA"), TEXT("false"));
				ASSERT_THAT(IsNotNull(VariableEntry));
				// Keep it private so rename replaces local references only (avoids the asset-registry project-wide path).
				Cast<IUAFRigVMVariableInterface>(VariableEntry)->SetVariableScope(EUAFVariableScope::Local, false);

				TArray<UEdGraphPin*> FromPins;
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariableNode(ParentGraph, AnimGraph, TEXT("VarA"), FAnimNextParamType::GetType<bool>(), FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Get, FromPins, FVector2f(-250.0f, 0.0f))));
				FromPins.Reset();
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariableNode(ParentGraph, AnimGraph, TEXT("VarA"), FAnimNextParamType::GetType<bool>(), FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Set, FromPins, FVector2f(-250.0f, 120.0f))));

				ASSERT_THAT(IsTrue(NodeVariableName(GetVariableNodeName) == FName(TEXT("VarA"))));
				ASSERT_THAT(IsTrue(NodeVariableName(SetVariableNodeName) == FName(TEXT("VarA"))));
			})
			.Then(TEXT("Rename VarA to VarRenamed"), [&]()
			{
				UE::UAF::UncookedOnly::FUtils::RenameVariable(VariableEntry, TEXT("VarRenamed"), true, false);
			})
			.Then(TEXT("Both nodes now reference VarRenamed"), [&]()
			{
				ASSERT_THAT(IsTrue(NodeVariableName(GetVariableNodeName) == FName(TEXT("VarRenamed"))));
				ASSERT_THAT(IsTrue(NodeVariableName(SetVariableNodeName) == FName(TEXT("VarRenamed"))));
			});
	}

	// Retyping a variable propagates the new type to the referencing node's value pin (internal retype path).
	TEST_METHOD(SetVariableType_RetypesReferencingNode)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext Animation Graph"), [&]()
			{
				CreateGraph();
			})
			.Then(TEXT("Add a private bool variable and a get node"), [&]()
			{
				VariableEntry = UAFTestsUtilities::AddVariable(AnimGraph, FAnimNextParamType::GetType<bool>(), TEXT("VarA"), TEXT("false"));
				ASSERT_THAT(IsNotNull(VariableEntry));
				// Keep it private so the retype replaces local references only (avoids the asset-registry project-wide path).
				Cast<IUAFRigVMVariableInterface>(VariableEntry)->SetVariableScope(EUAFVariableScope::Local, false);

				TArray<UEdGraphPin*> FromPins;
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariableNode(ParentGraph, AnimGraph, TEXT("VarA"), FAnimNextParamType::GetType<bool>(), FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Get, FromPins, FVector2f(-250.0f, 0.0f))));

				ASSERT_THAT(IsTrue(NodeValuePinCPPType(GetVariableNodeName) == TEXT("bool")));
			})
			.Then(TEXT("Retype VarA to float"), [&]()
			{
				UE::UAF::UncookedOnly::FUtils::SetVariableType(VariableEntry, FAnimNextParamType::GetType<float>(), true, false);
			})
			.Then(TEXT("The node's value pin is now float"), [&]()
			{
				ASSERT_THAT(IsTrue(NodeVariableName(GetVariableNodeName) == FName(TEXT("VarA"))));
				ASSERT_THAT(IsTrue(NodeValuePinCPPType(GetVariableNodeName) == TEXT("float")));
			});
	}

	// Replacing a local variable reference with a variable from another (shared) asset swaps the plain
	// variable node for a shared-variable node (cross-asset repoint path).
	TEST_METHOD(ReplaceLocalWithSharedVariable_SwapsToSharedNode)
	{
		TestCommandBuilder
			.Do(TEXT("Create a shared-variables asset with a public bool variable"), [&]()
			{
				UObject* FactoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), TEXT("VarRefSharedVars"));
				SharedVariablesAsset = CastChecked<UUAFSharedVariables>(FactoryObject);
				ASSERT_THAT(IsNotNull(SharedVariablesAsset));

				UAnimNextVariableEntry* SharedEntry = UAFTestsUtilities::AddVariable(SharedVariablesAsset, FAnimNextParamType::GetType<bool>(), TEXT("SharedVar"), TEXT("false"));
				ASSERT_THAT(IsNotNull(SharedEntry));
			})
			.Then(TEXT("Create anim graph with a local bool variable and a get node"), [&]()
			{
				CreateGraph();

				UAnimNextVariableEntry* LocalEntry = UAFTestsUtilities::AddVariable(AnimGraph, FAnimNextParamType::GetType<bool>(), TEXT("LocalVar"), TEXT("false"));
				ASSERT_THAT(IsNotNull(LocalEntry));

				TArray<UEdGraphPin*> FromPins;
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariableNode(ParentGraph, AnimGraph, TEXT("LocalVar"), FAnimNextParamType::GetType<bool>(), FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Get, FromPins, FVector2f(-250.0f, 0.0f))));

				// Starts as a plain (non-shared) variable node.
				URigVMNode* Node = ControllerGraph->FindNodeByName(FName(GetVariableNodeName));
				ASSERT_THAT(IsNotNull(Cast<URigVMVariableNode>(Node)));
				ASSERT_THAT(IsNull(Cast<UUAFSharedVariableNode>(Node)));
			})
			.Then(TEXT("Replace LocalVar with the shared SharedVar"), [&]()
			{
				const FAnimNextSoftVariableReference Find = FAnimNextSoftVariableReference::FromName(TEXT("LocalVar"), FSoftObjectPath(AnimGraph));
				const FAnimNextSoftVariableReference Replace = FAnimNextSoftVariableReference::FromName(TEXT("SharedVar"), FSoftObjectPath(SharedVariablesAsset));
				UE::UAF::UncookedOnly::FUtils::ReplaceVariableReferences(EditorData, Find, Replace);
			})
			.Then(TEXT("A shared-variable node referencing SharedVar now exists"), [&]()
			{
				bool bFoundSharedNode = false;
				for (const URigVMNode* Node : ControllerGraph->GetNodes())
				{
					if (const UUAFSharedVariableNode* SharedNode = Cast<UUAFSharedVariableNode>(Node))
					{
						if (SharedNode->GetVariableName() == FName(TEXT("SharedVar")))
						{
							bFoundSharedNode = true;
							break;
						}
					}
				}
				ASSERT_THAT(IsTrue(bFoundSharedNode));
			});
	}

	// Replacing an internal variable-node reference with a DIFFERENT local variable is a no-op: the node keeps its
	// original reference. The node fix-up ops match by the replacement variable's GUID, which the existing node
	// does not carry, so nothing is rewritten. This is a pre-existing limitation, identical in the old and new
	// code paths (NOT a regression) - only bindings, same-variable rename/retype, cross-asset repoint, and removal
	// rewrite variable-node references. Characterization test to guard against silent change.
	TEST_METHOD(ReplaceInternalVariableNode_WithDifferentLocalVariable)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext Animation Graph"), [&]()
			{
				CreateGraph();
			})
			.Then(TEXT("Add two bool variables and a get node for VarA"), [&]()
			{
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(AnimGraph, FAnimNextParamType::GetType<bool>(), TEXT("VarA"), TEXT("false"))));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(AnimGraph, FAnimNextParamType::GetType<bool>(), TEXT("VarB"), TEXT("false"))));

				TArray<UEdGraphPin*> FromPins;
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariableNode(ParentGraph, AnimGraph, TEXT("VarA"), FAnimNextParamType::GetType<bool>(), FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Get, FromPins, FVector2f(-250.0f, 0.0f))));
				ASSERT_THAT(IsTrue(NodeVariableName(GetVariableNodeName) == FName(TEXT("VarA"))));
			})
			.Then(TEXT("Replace VarA with VarB"), [&]()
			{
				const FAnimNextSoftVariableReference Find = FAnimNextSoftVariableReference::FromName(TEXT("VarA"), FSoftObjectPath(AnimGraph));
				const FAnimNextSoftVariableReference Replace = FAnimNextSoftVariableReference::FromName(TEXT("VarB"), FSoftObjectPath(AnimGraph));
				UE::UAF::UncookedOnly::FUtils::ReplaceVariableReferences(EditorData, Find, Replace);
			})
			.Then(TEXT("The node still references VarA (no-op, consistent old vs new)"), [&]()
			{
				ASSERT_THAT(IsTrue(NodeVariableName(GetVariableNodeName) == FName(TEXT("VarA"))));
			});
	}

	// Replacing a shared-variable NODE's reference with None removes the node (shared-node source -> None path).
	TEST_METHOD(ReplaceSharedVariableNode_WithNone_RemovesNode)
	{
		TestCommandBuilder
			.Do(TEXT("Create a shared-variables asset with a bool variable"), [&]()
			{
				CreateSharedVariables(TEXT("VarRefSharedVarsA"), TEXT("SharedVar"), SharedVariablesAsset);
			})
			.Then(TEXT("Create anim graph with a shared-variable node referencing SharedVar"), [&]()
			{
				CreateGraph();
				AddSharedVariableNode(SharedVariablesAsset, TEXT("SharedVar"));
				ASSERT_THAT(IsTrue(HasSharedNodeReferencing(FName(TEXT("SharedVar")))));
			})
			.Then(TEXT("Replace SharedVar with None"), [&]()
			{
				const FAnimNextSoftVariableReference Find = FAnimNextSoftVariableReference::FromName(TEXT("SharedVar"), FSoftObjectPath(SharedVariablesAsset));
				UE::UAF::UncookedOnly::FUtils::ReplaceVariableReferences(EditorData, Find, FAnimNextSoftVariableReference());
			})
			.Then(TEXT("The shared-variable node is removed"), [&]()
			{
				ASSERT_THAT(IsFalse(HasSharedNodeReferencing(FName(TEXT("SharedVar")))));
				ASSERT_THAT(IsTrue(CountVariableNodes() == 0));
			});
	}

	// Replacing a shared-variable NODE with a LOCAL variable swaps it to a plain variable node
	// (shared-node source -> same-asset local: ReplaceSharedVariableNodeWithVariableNode).
	TEST_METHOD(ReplaceSharedVariableNode_WithLocalVariable_SwapsToPlainNode)
	{
		TestCommandBuilder
			.Do(TEXT("Create a shared-variables asset with a bool variable"), [&]()
			{
				CreateSharedVariables(TEXT("VarRefSharedVarsA"), TEXT("SharedVar"), SharedVariablesAsset);
			})
			.Then(TEXT("Create anim graph with a local var and a shared-variable node"), [&]()
			{
				CreateGraph();
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(AnimGraph, FAnimNextParamType::GetType<bool>(), TEXT("LocalVar"), TEXT("false"))));
				AddSharedVariableNode(SharedVariablesAsset, TEXT("SharedVar"));
				ASSERT_THAT(IsTrue(HasSharedNodeReferencing(FName(TEXT("SharedVar")))));
			})
			.Then(TEXT("Replace SharedVar with the local LocalVar"), [&]()
			{
				const FAnimNextSoftVariableReference Find = FAnimNextSoftVariableReference::FromName(TEXT("SharedVar"), FSoftObjectPath(SharedVariablesAsset));
				const FAnimNextSoftVariableReference Replace = FAnimNextSoftVariableReference::FromName(TEXT("LocalVar"), FSoftObjectPath(AnimGraph));
				UE::UAF::UncookedOnly::FUtils::ReplaceVariableReferences(EditorData, Find, Replace);
			})
			.Then(TEXT("The node is now a plain variable node referencing LocalVar"), [&]()
			{
				ASSERT_THAT(IsFalse(HasSharedNodeReferencing(FName(TEXT("SharedVar")))));
				ASSERT_THAT(IsTrue(HasPlainVariableNodeReferencing(FName(TEXT("LocalVar")))));
			});
	}

	// Replacing a shared-variable NODE with a variable from a DIFFERENT shared asset re-points it
	// (shared-node source -> different shared asset: RefreshSharedVariableNode + dependency add).
	TEST_METHOD(ReplaceSharedVariableNode_WithDifferentSharedVariable_Refreshes)
	{
		TestCommandBuilder
			.Do(TEXT("Create two shared-variables assets"), [&]()
			{
				CreateSharedVariables(TEXT("VarRefSharedVarsA"), TEXT("SharedVarA"), SharedVariablesAsset);
				CreateSharedVariables(TEXT("VarRefSharedVarsB"), TEXT("SharedVarB"), SharedVariablesAssetB);
			})
			.Then(TEXT("Create anim graph with a shared-variable node referencing SharedVarA"), [&]()
			{
				CreateGraph();
				AddSharedVariableNode(SharedVariablesAsset, TEXT("SharedVarA"));
				ASSERT_THAT(IsTrue(HasSharedNodeReferencing(FName(TEXT("SharedVarA")))));
			})
			.Then(TEXT("Replace SharedVarA with SharedVarB (different shared asset)"), [&]()
			{
				const FAnimNextSoftVariableReference Find = FAnimNextSoftVariableReference::FromName(TEXT("SharedVarA"), FSoftObjectPath(SharedVariablesAsset));
				const FAnimNextSoftVariableReference Replace = FAnimNextSoftVariableReference::FromName(TEXT("SharedVarB"), FSoftObjectPath(SharedVariablesAssetB));
				UE::UAF::UncookedOnly::FUtils::ReplaceVariableReferences(EditorData, Find, Replace);
			})
			.Then(TEXT("The node now references SharedVarB"), [&]()
			{
				ASSERT_THAT(IsFalse(HasSharedNodeReferencing(FName(TEXT("SharedVarA")))));
				ASSERT_THAT(IsTrue(HasSharedNodeReferencing(FName(TEXT("SharedVarB")))));
			});
	}

	// Two state-tree conditions of the same struct type, each binding its bindable to a DIFFERENT variable.
	// Replacing one variable must rewrite only the originating condition's binding and leave the sibling's intact.
	// State-tree nodes are structs sharing the asset as owner and the same property path, so the pre-fix override
	// (which matched on property path alone) rewrote both and clobbered the sibling - the regression this guards.
	TEST_METHOD(ReplaceBindableBinding_StateTree_ScopedToOriginatingNode)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext State Tree with three bool variables"), [&]()
			{
				CreateStateTree();
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(StateTreeAsset, FAnimNextParamType::GetType<bool>(), TEXT("VarA"), TEXT("false"))));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(StateTreeAsset, FAnimNextParamType::GetType<bool>(), TEXT("VarB"), TEXT("false"))));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(StateTreeAsset, FAnimNextParamType::GetType<bool>(), TEXT("VarX"), TEXT("false"))));
			})
			.Then(TEXT("Add two bool-compare conditions bound to VarA and VarB"), [&]()
			{
				AddBoolConditionBoundToVariable(FName(TEXT("VarA")));
				AddBoolConditionBoundToVariable(FName(TEXT("VarB")));
				ASSERT_THAT(IsTrue(ConditionBoundVariable(0) == FName(TEXT("VarA"))));
				ASSERT_THAT(IsTrue(ConditionBoundVariable(1) == FName(TEXT("VarB"))));
			})
			.Then(TEXT("Replace VarA with VarX"), [&]()
			{
				const FAnimNextSoftVariableReference Find = FAnimNextSoftVariableReference::FromName(TEXT("VarA"), FSoftObjectPath(StateTreeAsset));
				const FAnimNextSoftVariableReference Replace = FAnimNextSoftVariableReference::FromName(TEXT("VarX"), FSoftObjectPath(StateTreeAsset));
				UE::UAF::UncookedOnly::FUtils::ReplaceVariableReferences(StateTreeEditorData, Find, Replace);
			})
			.Then(TEXT("Only the first condition is repointed; the sibling still sources VarB"), [&]()
			{
				ASSERT_THAT(IsTrue(ConditionBoundVariable(0) == FName(TEXT("VarX"))));
				ASSERT_THAT(IsTrue(ConditionBoundVariable(1) == FName(TEXT("VarB"))));
			});
	}

	// A bindable nested inside a TInstancedStruct: a Run Anim Node's AnimNode pin (FUAFAnimNodeDescEx) whose BaseNode
	// is a BlendByBool desc, with its BoolValue bound to a variable. The write-back must step into the instanced
	// struct to reach BoolValue - matching the discovered property path alone isn't enough. (Real repro shape.)
	TEST_METHOD(ReplaceBindableBinding_RigVM_InstancedStructNestedBindable)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext Animation Graph with two bool variables"), [&]()
			{
				CreateGraph();
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(AnimGraph, FAnimNextParamType::GetType<bool>(), TEXT("VarA"), TEXT("false"))));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(AnimGraph, FAnimNextParamType::GetType<bool>(), TEXT("VarB"), TEXT("false"))));
			})
			.Then(TEXT("Add a Run Anim Node whose BlendByBool base binds BoolValue to VarA"), [&]()
			{
				URigVMUnitNode* RunNode = Controller->AddUnitNodeFromStructPath(TEXT("/Script/UAFAnimNode.RigUnit_RunAnimNode_v2"), TEXT("Execute"), FVector2D::ZeroVector);
				ASSERT_THAT(IsNotNull(RunNode));
				RunAnimNodeName = RunNode->GetFName().ToString();

				URigVMPin* AnimNodePin = RunNode->FindPin(TEXT("AnimNode"));
				ASSERT_THAT(IsNotNull(AnimNodePin));

				UE::UAF::FUAFAnimNodeDescEx Desc;
				TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Base = TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>::Make<UE::UAF::FUAFBlendByBoolNodeDesc>();
				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Variable;
				Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("VarA"), AnimGraph);
				Base.GetMutable<UE::UAF::FUAFBlendByBoolNodeDesc>().BoolValue.SetBinding(Binding);
				Desc.SetBase(Base);

				FString DescText;
				UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DescText, &Desc, nullptr, nullptr, PPF_SerializedAsImportText, nullptr);
				ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(AnimNodePin->GetPinPath(), DescText, true)));

				ASSERT_THAT(IsTrue(AnimNodeBaseBoolVariable() == FName(TEXT("VarA"))));
			})
			.Then(TEXT("Replace VarA with VarB"), [&]()
			{
				const FAnimNextSoftVariableReference Find = FAnimNextSoftVariableReference::FromName(TEXT("VarA"), FSoftObjectPath(AnimGraph));
				const FAnimNextSoftVariableReference Replace = FAnimNextSoftVariableReference::FromName(TEXT("VarB"), FSoftObjectPath(AnimGraph));
				UE::UAF::UncookedOnly::FUtils::ReplaceVariableReferences(EditorData, Find, Replace);
			})
			.Then(TEXT("The nested BlendByBool.BoolValue binding now sources VarB"), [&]()
			{
				ASSERT_THAT(IsTrue(AnimNodeBaseBoolVariable() == FName(TEXT("VarB"))));
			});
	}

	// Replacing a bindable's variable with None clears the binding (ClearBinding), here on the BlendByBool BoolValue
	// nested inside the Run Anim Node's instanced-struct BaseNode.
	TEST_METHOD(ReplaceBindableBinding_RigVM_InstancedStructClearWithNone)
	{
		TestCommandBuilder
			.Do(TEXT("Create AnimNext Animation Graph with a bool variable"), [&]()
			{
				CreateGraph();
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(AnimGraph, FAnimNextParamType::GetType<bool>(), TEXT("VarA"), TEXT("false"))));
			})
			.Then(TEXT("Add a Run Anim Node whose BlendByBool base binds BoolValue to VarA"), [&]()
			{
				URigVMUnitNode* RunNode = Controller->AddUnitNodeFromStructPath(TEXT("/Script/UAFAnimNode.RigUnit_RunAnimNode_v2"), TEXT("Execute"), FVector2D::ZeroVector);
				ASSERT_THAT(IsNotNull(RunNode));
				RunAnimNodeName = RunNode->GetFName().ToString();

				URigVMPin* AnimNodePin = RunNode->FindPin(TEXT("AnimNode"));
				ASSERT_THAT(IsNotNull(AnimNodePin));

				UE::UAF::FUAFAnimNodeDescEx Desc;
				TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Base = TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>::Make<UE::UAF::FUAFBlendByBoolNodeDesc>();
				FUAFPropertyBinding Binding;
				Binding.SourceType = EUAFBindingSourceType::Variable;
				Binding.SourceVariable = FAnimNextVariableReference::FromName(TEXT("VarA"), AnimGraph);
				Base.GetMutable<UE::UAF::FUAFBlendByBoolNodeDesc>().BoolValue.SetBinding(Binding);
				Desc.SetBase(Base);

				FString DescText;
				UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ExportText(DescText, &Desc, nullptr, nullptr, PPF_SerializedAsImportText, nullptr);
				ASSERT_THAT(IsTrue(Controller->SetPinDefaultValue(AnimNodePin->GetPinPath(), DescText, true)));

				ASSERT_THAT(IsTrue(AnimNodeBaseBoolVariable() == FName(TEXT("VarA"))));
			})
			.Then(TEXT("Replace VarA with None"), [&]()
			{
				const FAnimNextSoftVariableReference Find = FAnimNextSoftVariableReference::FromName(TEXT("VarA"), FSoftObjectPath(AnimGraph));
				UE::UAF::UncookedOnly::FUtils::ReplaceVariableReferences(EditorData, Find, FAnimNextSoftVariableReference());
			})
			.Then(TEXT("The nested binding is cleared"), [&]()
			{
				ASSERT_THAT(IsTrue(AnimNodeBaseBoolVariable() == NAME_None));
			});
	}

	// A layer-stack layer binds one of its bindables to a variable; replacing that variable must rewrite the layer's
	// binding. Layering scopes the write-back by the owning object (the layer UObject), so this covers that override
	// and confirms the owning-bindable plumbing added for StateTree leaves the owning-object-scoped path intact.
	TEST_METHOD(ReplaceBindableBinding_Layering_RewritesLayerBinding)
	{
		TestCommandBuilder
			.Do(TEXT("Create a layer stack with two name variables and an empty layer"), [&]()
			{
				// An asset-less layer can't generate a valid layer graph; the binding rewrite under test is unaffected.
				TestRunner->AddExpectedError(TEXT("Failed to link final Layer and Graph Output pin"), EAutomationExpectedErrorFlags::Contains, -1);

				CreateLayerStack();
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(LayerStackAsset, FAnimNextParamType::GetType<FName>(), TEXT("VarA"), TEXT("None"))));
				ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(LayerStackAsset, FAnimNextParamType::GetType<FName>(), TEXT("VarB"), TEXT("None"))));
			})
			.Then(TEXT("Bind the layer's cached-pose-name bindable to VarA"), [&]()
			{
				BindLayerBindableToVariable(FName(TEXT("VarA")));
				ASSERT_THAT(IsTrue(LayerBoundVariable() == FName(TEXT("VarA"))));
			})
			.Then(TEXT("Replace VarA with VarB"), [&]()
			{
				const FAnimNextSoftVariableReference Find = FAnimNextSoftVariableReference::FromName(TEXT("VarA"), FSoftObjectPath(LayerStackAsset));
				const FAnimNextSoftVariableReference Replace = FAnimNextSoftVariableReference::FromName(TEXT("VarB"), FSoftObjectPath(LayerStackAsset));
				UE::UAF::UncookedOnly::FUtils::ReplaceVariableReferences(LayerStackEditorData, Find, Replace);
			})
			.Then(TEXT("The layer binding now sources VarB"), [&]()
			{
				ASSERT_THAT(IsTrue(LayerBoundVariable() == FName(TEXT("VarB"))));
			});
	}

	// Verifies our AR-data-version STAMP end to end: an asset that exports its registry data carries the current
	// version (so the cross-project gate treats a freshly-exported asset as up-to-date), while an asset with no
	// version tag reads as out of date (what the gate force-loads instead of trusting). Constructing an FAssetData
	// from the editor data runs its GetAssetRegistryTags - i.e. the stamp we add - so this exercises our code, not
	// just a hand-built tag.
	// NOTE: the full ReplaceVariableReferencesAcrossProject force-load flow needs AR-registered on-disk assets, which
	// this transient automation harness cannot provide, so that end-to-end path is not covered here.
	TEST_METHOD(AssetRegistryDataVersion_StampedOnExport_AbsentReadsStale)
	{
		using namespace UE::UAF::UncookedOnly;
		TestCommandBuilder
			.Do(TEXT("Create AnimNext Animation Graph"), [&]()
			{
				CreateGraph();
			})
			.Then(TEXT("Exported AR data is stamped with the current version, at/above the gate's minimum"), [&]()
			{
				// FAssetData(UObject*) gathers tags via the editor data's GetAssetRegistryTags, running our stamp.
				const FAssetData ExportedData(EditorData);
				ASSERT_THAT(IsTrue(FUtils::GetAssetRegistryDataVersion(ExportedData) == FUAFAssetRegistryDataVersion::LatestVersion));
				ASSERT_THAT(IsTrue(FUtils::GetAssetRegistryDataVersion(ExportedData) >= FUAFAssetRegistryDataVersion::VariableReferenceExportsIncludeOutputBindings));
			})
			.Then(TEXT("An asset with no version tag reads as out of date (below the gate minimum -> force-load)"), [&]()
			{
				const FAssetData Untagged(FName(TEXT("/Game/VarRefVersionStale")), FName(TEXT("/Game")), FName(TEXT("VarRefVersionStale")), UUAFAnimGraph::StaticClass()->GetClassPathName());
				ASSERT_THAT(IsTrue(FUtils::GetAssetRegistryDataVersion(Untagged) < FUAFAssetRegistryDataVersion::VariableReferenceExportsIncludeOutputBindings));
			});
	}

protected:
	// The variable name a variable node currently references (None if the node is missing / not a variable node).
	FName NodeVariableName(const FString& InNodeName)
	{
		const URigVMVariableNode* VariableNode = Cast<URigVMVariableNode>(ControllerGraph->FindNodeByName(FName(InNodeName)));
		return VariableNode ? VariableNode->GetVariableName() : NAME_None;
	}

	// The CPP type of a variable node's value pin (empty if the node/pin is missing).
	FString NodeValuePinCPPType(const FString& InNodeName)
	{
		const URigVMVariableNode* VariableNode = Cast<URigVMVariableNode>(ControllerGraph->FindNodeByName(FName(InNodeName)));
		const URigVMPin* ValuePin = VariableNode ? VariableNode->GetValuePin() : nullptr;
		return ValuePin ? ValuePin->GetCPPType() : FString();
	}

	// True if any shared-variable node in the graph references InVarName.
	bool HasSharedNodeReferencing(FName InVarName)
	{
		for (const URigVMNode* Node : ControllerGraph->GetNodes())
		{
			const UUAFSharedVariableNode* SharedNode = Cast<UUAFSharedVariableNode>(Node);
			if (SharedNode && SharedNode->GetVariableName() == InVarName)
			{
				return true;
			}
		}
		return false;
	}

	// True if any plain (non-shared) variable node in the graph references InVarName.
	bool HasPlainVariableNodeReferencing(FName InVarName)
	{
		for (const URigVMNode* Node : ControllerGraph->GetNodes())
		{
			const URigVMVariableNode* VariableNode = Cast<URigVMVariableNode>(Node);
			if (VariableNode && Cast<UUAFSharedVariableNode>(Node) == nullptr && VariableNode->GetVariableName() == InVarName)
			{
				return true;
			}
		}
		return false;
	}

	// Number of variable nodes (plain + shared) in the graph.
	int32 CountVariableNodes()
	{
		int32 Count = 0;
		for (const URigVMNode* Node : ControllerGraph->GetNodes())
		{
			if (Cast<URigVMVariableNode>(Node))
			{
				++Count;
			}
		}
		return Count;
	}

	// Creates a shared-variables asset holding one public bool variable (out-param: ASSERT_THAT requires a void return).
	void CreateSharedVariables(const FString& InAssetName, const FString& InVariableName, UUAFSharedVariables*& OutShared)
	{
		UObject* FactoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFSharedVariablesFactory>(), UUAFSharedVariables::StaticClass(), InAssetName);
		OutShared = CastChecked<UUAFSharedVariables>(FactoryObject);
		ASSERT_THAT(IsNotNull(OutShared));
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddVariable(OutShared, FAnimNextParamType::GetType<bool>(), InVariableName, TEXT("false"))));
	}

	// Adds the shared-variables dependency to the current graph and a shared-variable node referencing InVariableName.
	void AddSharedVariableNode(UUAFSharedVariables* InSharedVariables, const FString& InVariableName)
	{
		ASSERT_THAT(IsNotNull(UAFTestsUtilities::AddSharedVariables(AnimGraph, InSharedVariables)));

		TArray<UEdGraphPin*> FromPins;
		UEdGraphNode* Node = UAFTestsUtilities::AddVariableNode(ParentGraph, InSharedVariables, InVariableName, FAnimNextParamType::GetType<bool>(), FAnimNextSchemaAction_Variable::EVariableAccessorChoice::Get, FromPins, FVector2f(-250.0f, 0.0f));
		ASSERT_THAT(IsNotNull(Node));
	}

	// The variable the Run Anim Node's BaseNode (BlendByBool) BoolValue bindable sources. Reads via the concrete
	// C++ types (not ResolvePathToBindable) so the assertion is independent of the resolver under test.
	FName AnimNodeBaseBoolVariable()
	{
		URigVMNode* RunNode = ControllerGraph->FindNodeByName(FName(RunAnimNodeName));
		URigVMPin* AnimNodePin = RunNode ? RunNode->FindPin(TEXT("AnimNode")) : nullptr;
		if (AnimNodePin == nullptr)
		{
			return NAME_None;
		}

		FInstancedStruct Instance;
		Instance.InitializeAs(UE::UAF::FUAFAnimNodeDescEx::StaticStruct());
		UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->ImportText(*AnimNodePin->GetDefaultValue(), Instance.GetMutableMemory(), nullptr, PPF_SerializedAsImportText, nullptr, UE::UAF::FUAFAnimNodeDescEx::StaticStruct()->GetName());

		const UE::UAF::FUAFAnimNodeDescEx& Desc = Instance.Get<UE::UAF::FUAFAnimNodeDescEx>();
		if (const UE::UAF::FUAFBlendByBoolNodeDesc* Blend = Desc.GetBase().GetPtr<UE::UAF::FUAFBlendByBoolNodeDesc>())
		{
			const FUAFPropertyBinding* Binding = Blend->BoolValue.GetBinding();
			return Binding ? Binding->SourceVariable.GetName() : NAME_None;
		}
		return NAME_None;
	}

	void CreateGraph()
	{
		const TSubclassOf<UUAFAnimGraphFactory> FactoryClass = UUAFAnimGraphFactory::StaticClass();
		UObject* FactoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFAnimGraphFactory>(GetTransientPackage(), FactoryClass.Get()), UUAFAnimGraph::StaticClass(), TEXT("VarRefReplaceGraph"));
		AnimGraph = CastChecked<UUAFAnimGraph>(FactoryObject);
		ASSERT_THAT(IsNotNull(AnimGraph));
		ASSERT_THAT(IsTrue(AssetEditorSubsystem->OpenEditorForAsset(AnimGraph)));

		EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(AnimGraph);
		ASSERT_THAT(IsNotNull(EditorData));
		IRigVMClientHost* ClientHost = CastChecked<IRigVMClientHost>(EditorData);
		Controller = ClientHost->GetControllerByName(TEXT("RigVMGraph"));
		ASSERT_THAT(IsNotNull(Controller));
		ControllerGraph = Controller->GetGraph();
		ASSERT_THAT(IsNotNull(ControllerGraph));
		ParentGraph = Cast<UEdGraph>(ClientHost->GetEditorObjectForRigVMGraph(ControllerGraph));
		ASSERT_THAT(IsNotNull(ParentGraph));
	}

	// Creates a state-tree asset and one root state to hang enter-conditions on.
	void CreateStateTree()
	{
		const TSubclassOf<UAnimNextStateTreeFactory> FactoryClass = UAnimNextStateTreeFactory::StaticClass();
		UObject* FactoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UAnimNextStateTreeFactory>(GetTransientPackage(), FactoryClass.Get()), UAnimNextStateTree::StaticClass(), TEXT("VarRefStateTree"));
		StateTreeAsset = CastChecked<UAnimNextStateTree>(FactoryObject);
		ASSERT_THAT(IsNotNull(StateTreeAsset));
		ASSERT_THAT(IsTrue(AssetEditorSubsystem->OpenEditorForAsset(StateTreeAsset)));

		StateTreeEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(StateTreeAsset);
		ASSERT_THAT(IsNotNull(StateTreeEditorData));

		UStateTreeEditorData* STEditorData = StateTreeAsset->StateTree ? Cast<UStateTreeEditorData>(StateTreeAsset->StateTree->EditorData) : nullptr;
		ASSERT_THAT(IsNotNull(STEditorData));
		StateTreeRootState = &STEditorData->AddRootState();
		ASSERT_THAT(IsNotNull(StateTreeRootState));
	}

	// Adds a UAFBoolCompareCondition enter-condition (loaded by struct path to avoid an internal-header dependency)
	// and binds its Value bindable to InVarName.
	void AddBoolConditionBoundToVariable(FName InVarName)
	{
		UScriptStruct* CondStruct = LoadObject<UScriptStruct>(nullptr, TEXT("/Script/UAFStateTree.UAFBoolCompareCondition"));
		ASSERT_THAT(IsNotNull(CondStruct));

		FStateTreeEditorNode& CondNode = StateTreeRootState->EnterConditions.AddDefaulted_GetRef();
		CondNode.InitializeAs(StateTreeRootState, CondStruct);

		FBindableValueBase* Bindable = UE::UAF::UncookedOnly::BindingPropertyUtils::ResolvePathToBindable(CondNode.Node.GetMutableMemory(), CondNode.Node.GetScriptStruct(), TEXT("Value"));
		ASSERT_THAT(IsNotNull(Bindable));

		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Binding.SourceVariable = FAnimNextVariableReference::FromName(InVarName, StateTreeAsset);
		Bindable->SetBinding(Binding);
	}

	// The variable a root-state enter-condition's Value bindable currently sources (None if missing / unbound).
	FName ConditionBoundVariable(int32 InIndex)
	{
		if (StateTreeRootState == nullptr || !StateTreeRootState->EnterConditions.IsValidIndex(InIndex))
		{
			return NAME_None;
		}

		FStateTreeEditorNode& CondNode = StateTreeRootState->EnterConditions[InIndex];
		if (FBindableValueBase* Bindable = UE::UAF::UncookedOnly::BindingPropertyUtils::ResolvePathToBindable(CondNode.Node.GetMutableMemory(), CondNode.Node.GetScriptStruct(), TEXT("Value")))
		{
			const FUAFPropertyBinding* Binding = Bindable->GetBinding();
			return Binding ? Binding->SourceVariable.GetName() : NAME_None;
		}
		return NAME_None;
	}

	// Creates a layer-stack asset with one empty (asset-less) layer on top of the base layer.
	void CreateLayerStack()
	{
		const TSubclassOf<UUAFLayerStackFactory> FactoryClass = UUAFLayerStackFactory::StaticClass();
		UObject* FactoryObject = UAFTestsUtilities::CreateFactoryObject(NewObject<UUAFLayerStackFactory>(GetTransientPackage(), FactoryClass.Get()), UUAFLayerStack::StaticClass(), TEXT("VarRefLayerStack"));
		LayerStackAsset = CastChecked<UUAFLayerStack>(FactoryObject);
		ASSERT_THAT(IsNotNull(LayerStackAsset));
		ASSERT_THAT(IsTrue(AssetEditorSubsystem->OpenEditorForAsset(LayerStackAsset)));

		LayerStackEditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(LayerStackAsset);
		ASSERT_THAT(IsNotNull(LayerStackEditorData));

		UUAFLayerStack_EditorData* LayerEditorData = Cast<UUAFLayerStack_EditorData>(LayerStackEditorData);
		ASSERT_THAT(IsNotNull(LayerEditorData));
		TestLayer = LayerEditorData->AddDefaultAssetBasedLayer(FAssetData());
		ASSERT_THAT(IsNotNull(TestLayer));
	}

	// Binds the layer's LayerCachedPoseName bindable (a bindable UPROPERTY directly on the layer) to InVarName.
	void BindLayerBindableToVariable(FName InVarName)
	{
		FBindableValueBase* Bindable = UE::UAF::UncookedOnly::BindingPropertyUtils::ResolvePathToBindable(TestLayer, TestLayer->GetClass(), TEXT("LayerCachedPoseName"));
		ASSERT_THAT(IsNotNull(Bindable));

		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Variable;
		Binding.SourceVariable = FAnimNextVariableReference::FromName(InVarName, LayerStackAsset);
		Bindable->SetBinding(Binding);
	}

	// The variable the layer's LayerCachedPoseName bindable currently sources (None if missing / unbound).
	FName LayerBoundVariable()
	{
		if (TestLayer == nullptr)
		{
			return NAME_None;
		}
		if (FBindableValueBase* Bindable = UE::UAF::UncookedOnly::BindingPropertyUtils::ResolvePathToBindable(TestLayer, TestLayer->GetClass(), TEXT("LayerCachedPoseName")))
		{
			const FUAFPropertyBinding* Binding = Bindable->GetBinding();
			return Binding ? Binding->SourceVariable.GetName() : NAME_None;
		}
		return NAME_None;
	}
};

#endif // WITH_EDITOR
#endif // WITH_DEV_AUTOMATION_TESTS
