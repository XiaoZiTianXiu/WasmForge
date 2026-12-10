// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#if WITH_DEV_AUTOMATION_TESTS
#if WITH_EDITOR

#include "UAFTestsUtilities.h"
#include "UAFTestBlueprintLibrary.h"

#include "AnimNextFunctionReference.h"
#include "BindableValue/UAFFunctionCall.h"
#include "RigVMFunctions/Animation/RigVMFunction_GetDeltaTime.h"
#include "RigVMModel/RigVMFunctionLibrary.h"
#include "RigVMModel/Nodes/RigVMFunctionReturnNode.h"
#include "RigVMModel/Nodes/RigVMUnitNode.h"
#include "RigVMModel/Nodes/RigVMVariableNode.h"
#include "RigVMModel/Nodes/RigVMFunctionReferenceNode.h"
#include "UncookedOnlyUtils.h"

DEFINE_LOG_CATEGORY(LogUAFCoverage);

namespace UAFTestsUtilities
{
	UObject* CreateFactoryObject(UFactory* InFactory, UClass* InClass, const FString& InPackageName)
	{
		if (!InClass || !InFactory)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid pointer instance provided.");
			return nullptr;
		}
		
		UPackage* NewPackage = CreatePackage(nullptr);
		if (!NewPackage)
		{
			UE_LOGF(LogUAFCoverage, Error, "Unable to create UPackage instance.");
			return nullptr;			
		}
		
		FName NewPackageName = InPackageName.Equals("") ? *FPaths::GetBaseFilename(NewPackage->GetName()) : FName(InPackageName);
		
		return InFactory->FactoryCreateNew(InClass, NewPackage, NewPackageName, RF_Public | RF_Standalone, NULL, GWarn);
	}

	UEdGraphNode* AddUnitNode(UEdGraph* InParentGraph, const FString& InScriptStructPath, TArray<UEdGraphPin*>& InFromPins, const FVector2f& InRigUnitLocation, const FString& InUnitNodeClassPath)
	{		
		if (!InParentGraph)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid UEdGraph instance provided.");
			return nullptr;
		}
		
		UScriptStruct* ScriptStruct = RigVMTypeUtils::FindObjectFromCPPTypeObjectPath<UScriptStruct>(InScriptStructPath);
		FText Category = NSLOCTEXT("Category", "Category", "Category");
		FText MenuDesc = NSLOCTEXT("Menu_Desc", "MenuDesc", "Menu Desc");
		FText ToolTip = NSLOCTEXT("Tool_Tip", "ToolTip", "Tool Tip");
		
		if (!ScriptStruct)
		{
			UE_LOGF(LogUAFCoverage, Error, "Could not find script struct '%ls' (is its module/plugin loaded?)", *InScriptStructPath);
			return nullptr;
		}

		UClass* UnitNodeClass = nullptr;
		if (InUnitNodeClassPath.IsEmpty())
		{
			UnitNodeClass = URigVMUnitNode::StaticClass();
		}
		else
		{
			UnitNodeClass = RigVMTypeUtils::FindObjectFromCPPTypeObjectPath<UClass>(InUnitNodeClassPath);
		}
		
		TSharedPtr<FAnimNextSchemaAction_RigUnit> RigUnitAction = MakeShared<FAnimNextSchemaAction_RigUnit>(UnitNodeClass,
																											ScriptStruct,
																											Category,
																											MenuDesc,
																											ToolTip);

		return RigUnitAction->PerformAction(InParentGraph, InFromPins, InRigUnitLocation);
	}

	URigVMLibraryNode* AddFunctionNode(UUAFRigVMAsset* InAnimNextAsset, const FString& InFunctionName)
	{
		if (!InAnimNextAsset)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid UUAFRigVMAsset instance provided.");
			return nullptr;
		}
		
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAnimNextAsset);
		return EditorData->AddFunction(FName(InFunctionName), true);
	}

	UAnimNextVariableEntry* AddVariable(UUAFRigVMAsset* InAnimNextAsset, const FAnimNextParamType& InVariableType, const FString& InVariableName, const FString& InDefaultValue)
	{
		if (!InAnimNextAsset)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid UUAFRigVMAsset instance provided.");
			return nullptr;
		}
		
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAnimNextAsset);
		return EditorData->AddVariable(FName(InVariableName), InVariableType, InDefaultValue);
	}

	UUAFSharedVariablesEntry* AddSharedVariables(UUAFRigVMAsset* InAnimNextAsset, UUAFSharedVariables* InSharedVariables)
	{
		if (!InAnimNextAsset)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid UUAFRigVMAsset instance provided.");
			return nullptr;
		}

		if (!InSharedVariables)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid UAnimNextSharedVariables instance provided.");
			return nullptr;
		}
		
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAnimNextAsset);
		return EditorData->AddSharedVariables(InSharedVariables);
	}

	UEdGraphNode* AddVariableNode(UEdGraph* InParentGraph, const UObject* InSourceObject, const FString& InVariableName, const FAnimNextParamType& InVariableType, const FAnimNextSchemaAction_Variable::EVariableAccessorChoice InVariableAccessorChoice, TArray<UEdGraphPin*>& InFromPins, const FVector2f& InVariableLocation)
	{
		if (!InParentGraph)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid UEdGraph instance provided.");
			return nullptr;
		}
				
		TSharedPtr<FAnimNextSchemaAction_Variable> VariableAction = MakeShared<FAnimNextSchemaAction_Variable>(FName(InVariableName), InSourceObject, InVariableType, InVariableAccessorChoice);
		return VariableAction->PerformAction(InParentGraph, InFromPins, InVariableLocation);
	}

	bool AddUnitOutputFunction(UUAFRigVMAsset* InAnimNextAsset, const FString& InFunctionName, UScriptStruct* InUnitStruct,
		const FString& InOutputPinName)
	{
		URigVMLibraryNode* FuncNode = AddFunctionNode(InAnimNextAsset, InFunctionName);
		if (FuncNode == nullptr
			|| AddPin(InAnimNextAsset, FuncNode, ERigVMPinDirection::Output, TEXT("ReturnValue"), TEXT("float"), NAME_None, TEXT("-1.0")) == nullptr)
		{
			return false;
		}

		URigVMController* Controller = UUAFRigVMAssetLibrary::GetController(InAnimNextAsset, FuncNode->GetContainedGraph());
		URigVMFunctionReturnNode* ReturnNode = FuncNode->GetReturnNode();
		if (Controller == nullptr || ReturnNode == nullptr)
		{
			return false;
		}

		URigVMUnitNode* UnitNode = Controller->AddUnitNode(InUnitStruct, TEXT("Execute"), FVector2D::ZeroVector, FString(), false);
		if (UnitNode == nullptr || !Controller->AddLink(UnitNode->FindPin(InOutputPinName), ReturnNode->FindPin(TEXT("ReturnValue")), false))
		{
			return false;
		}

		UUAFTestBlueprintLibrary::MarkFunctionAsPublic(InAnimNextAsset, FName(InFunctionName));
		return true;
	}

	bool AddDeltaTimeFunction(UUAFRigVMAsset* InAnimNextAsset, const FString& InFunctionName)
	{
		return AddUnitOutputFunction(InAnimNextAsset, InFunctionName, FRigVMFunction_GetDeltaTime::StaticStruct(),
			GET_MEMBER_NAME_STRING_CHECKED(FRigVMFunction_GetDeltaTime, Result));
	}

	FUAFPropertyBinding MakeSystemFunctionBinding(const UUAFSystem* InSystem, const FString& InFunctionName)
	{
		FUAFPropertyBinding Binding;
		Binding.SourceType = EUAFBindingSourceType::Function;
		Binding.FunctionCall = FUAFFunctionCall(FAnimNextFunctionReference::FromEventName(
			UE::UAF::UncookedOnly::FUtils::MakeFunctionWrapperEventFName(FName(InFunctionName)), InSystem), {});
		return Binding;
	}

	URigVMPin* AddPin(UUAFRigVMAsset* InAnimNextAsset, URigVMLibraryNode* InLibraryNode, ERigVMPinDirection InDirection, const FString& InCPPName, const FString& InCPPType, const FName& InCPPTypeObjectPath, const FString& InDefaultValue)
	{
		if (!InAnimNextAsset || !InLibraryNode)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid pointer instance provided.");
			return nullptr;
		}

		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAnimNextAsset);
		URigVMGraph* FunctionGraph = InLibraryNode->GetContainedGraph();
		URigVMController* Controller = CastChecked<IRigVMClientHost>(EditorData)->GetController(FunctionGraph);		
		const FName NewPinName = Controller->AddExposedPin(FName(InCPPName), InDirection, InCPPType, InCPPTypeObjectPath, InDefaultValue);
		
		URigVMPin* NewPin;
		switch (InDirection)
		{
			case ERigVMPinDirection::Input:
				NewPin = InLibraryNode->GetEntryNode()->FindPin(NewPinName.ToString());			
				break;
			case ERigVMPinDirection::Output:
				NewPin = InLibraryNode->GetReturnNode()->FindPin(NewPinName.ToString());
				break;
			default:
				NewPin = nullptr;
				break;
		}
		
		return NewPin;
	}

	bool AddLink(UUAFRigVMAsset* InAnimNextAsset, const FString& InOutputPinPath, const FString& InInputPinPath)
	{
		if (!InAnimNextAsset)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid pointer instance provided.");
			return false;
		}
		
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAnimNextAsset);
		URigVMController* Controller = CastChecked<IRigVMClientHost>(EditorData)->GetControllerByName("RigVMGraph");
		return Controller->AddLink(InOutputPinPath, InInputPinPath);
	}

	bool SetNodeSelection(UUAFRigVMAsset* InAnimNextAsset, const TArray<FName>& InNodeNames)
	{
		if (!InAnimNextAsset)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid pointer instance provided.");
			return false;
		}
		
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAnimNextAsset);
		URigVMController* Controller = CastChecked<IRigVMClientHost>(EditorData)->GetControllerByName("RigVMGraph");
		return Controller->SetNodeSelection(InNodeNames);
	}

	URigVMCollapseNode* CollapseNodes(UUAFRigVMAsset* InAnimNextAsset, const TArray<FName>& InNodeNames, const FString& InCollapseNodeName, bool InCollapseToFunction)
	{
		if (SetNodeSelection(InAnimNextAsset, InNodeNames))
		{
			UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAnimNextAsset);
			URigVMController* Controller = CastChecked<IRigVMClientHost>(EditorData)->GetControllerByName("RigVMGraph");			
			Controller->OpenUndoBracket(TEXT("Collapse Node"));
			URigVMCollapseNode* CollapseNode = Controller->CollapseNodes(InNodeNames, InCollapseNodeName);
			if (InCollapseToFunction)
			{
				Controller->PromoteCollapseNodeToFunctionReferenceNode(CollapseNode->GetFName());
			}
			Controller->CloseUndoBracket();
			return CollapseNode;
		}

		return nullptr;
	}

	URigVMVariableNode* AddVariableGetterNode(UUAFRigVMAsset* InAnimNextAsset, URigVMGraph* InContainedGraph, const FName& InVariableName, const FString& InCPPType, UObject* InCPPTypeObject)
	{
		if (!InAnimNextAsset || !InContainedGraph)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid pointer instance provided.");
			return nullptr;
		}

		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAnimNextAsset);
		URigVMController* Controller = CastChecked<IRigVMClientHost>(EditorData)->GetController(InContainedGraph);
		return Controller->AddVariableNode(InVariableName, InCPPType, InCPPTypeObject, /*bIsGetter*/true, /*DefaultValue*/FString(), FVector2D::ZeroVector, /*NodeName*/FString(), /*bSetupUndoRedo*/true);
	}

	bool LinkPinsInGraph(UUAFRigVMAsset* InAnimNextAsset, URigVMGraph* InContainedGraph, const FString& InOutputPinPath, const FString& InInputPinPath)
	{
		if (!InAnimNextAsset || !InContainedGraph)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid pointer instance provided.");
			return false;
		}

		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAnimNextAsset);
		URigVMController* Controller = CastChecked<IRigVMClientHost>(EditorData)->GetController(InContainedGraph);
		return Controller->AddLink(InOutputPinPath, InInputPinPath);
	}

	URigVMFunctionReferenceNode* AddExternalFunctionRefInGraph(UUAFRigVMAsset* InAnimNextAsset, URigVMGraph* InContainedGraph, UUAFRigVMAsset* InHostAsset, const FName& InFunctionName)
	{
		if (!InAnimNextAsset || !InContainedGraph || !InHostAsset)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid pointer instance provided.");
			return nullptr;
		}

		URigVMFunctionLibrary* HostLibrary = UUAFRigVMAssetLibrary::GetLocalFunctionLibrary(InHostAsset);
		if (!HostLibrary)
		{
			return nullptr;
		}

		const FString HostPath = HostLibrary->GetFunctionHostObjectPath().ToString();
		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAnimNextAsset);
		URigVMController* Controller = CastChecked<IRigVMClientHost>(EditorData)->GetController(InContainedGraph);
		return Controller->AddExternalFunctionReferenceNode(HostPath, InFunctionName, FVector2D::ZeroVector, /*NodeName*/FString(), /*bSetupUndoRedo*/true);
	}

	UUAFRigVMAssetEntry* FindEntryByName(UUAFRigVMAsset* InAnimNextAsset, const FName& InEntryName)
	{
		if (!InAnimNextAsset)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid UUAFRigVMAsset instance provided.");
			return nullptr;
		}

		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAnimNextAsset);
		return EditorData->FindEntry(InEntryName);
	}

	bool RemoveEntryByName(UUAFRigVMAsset* InAnimNextAsset, const FName& InEntryName)
	{
		UUAFRigVMAssetEntry* Entry = FindEntryByName(InAnimNextAsset, InEntryName);
		if (!Entry)
		{
			return false;
		}
		return UUAFRigVMAssetLibrary::RemoveEntry(InAnimNextAsset, Entry, /*bSetupUndoRedo*/true, /*bPrintPythonCommand*/false);
	}

	URigVMLibraryNode* FindFunctionInLibrary(UUAFRigVMAsset* InAnimNextAsset, const FName& InFunctionName)
	{
		if (!InAnimNextAsset)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid UUAFRigVMAsset instance provided.");
			return nullptr;
		}

		URigVMFunctionLibrary* Library = UUAFRigVMAssetLibrary::GetLocalFunctionLibrary(InAnimNextAsset);
		if (!Library)
		{
			return nullptr;
		}
		return Library->FindFunction(InFunctionName);
	}

	bool RemoveFunctionByName(UUAFRigVMAsset* InAnimNextAsset, const FName& InFunctionName)
	{
		if (!InAnimNextAsset)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid UUAFRigVMAsset instance provided.");
			return false;
		}

		URigVMFunctionLibrary* Library = UUAFRigVMAssetLibrary::GetLocalFunctionLibrary(InAnimNextAsset);
		if (!Library)
		{
			return false;
		}

		URigVMController* Controller = UUAFRigVMAssetLibrary::GetController(InAnimNextAsset, Library);
		if (!Controller)
		{
			return false;
		}
		return Controller->RemoveFunctionFromLibrary(InFunctionName, /*bSetupUndoRedo*/true);
	}

	bool RemoveNodeInGraph(UUAFRigVMAsset* InAnimNextAsset, URigVMGraph* InContainedGraph, const FName& InNodeName)
	{
		if (!InAnimNextAsset || !InContainedGraph)
		{
			UE_LOGF(LogUAFCoverage, Error, "Invalid pointer instance provided.");
			return false;
		}

		UUAFRigVMAssetEditorData* EditorData = UE::UAF::UncookedOnly::FUtils::GetEditorData(InAnimNextAsset);
		URigVMController* Controller = CastChecked<IRigVMClientHost>(EditorData)->GetController(InContainedGraph);
		return Controller->RemoveNodeByName(InNodeName, /*bSetupUndoRedo*/true);
	}
}

#endif
#endif
