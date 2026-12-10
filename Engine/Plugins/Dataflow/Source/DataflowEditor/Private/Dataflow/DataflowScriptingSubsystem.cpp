// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Dataflow/DataflowScriptingSubsystem.h"

#include "Algo/Count.h"
#include "Algo/Transform.h"
#include "AssetRegistry/AssetData.h"
#include "AssetScriptingUtils.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Dataflow/AssetDefinition_DataflowAsset.h"
#include "Dataflow/DataflowAssetEditUtils.h"
#include "Dataflow/DataflowConnection.h"
#include "Dataflow/DataflowEdNode.h"
#include "Dataflow/DataflowEditorCommands.h"
#include "Dataflow/DataflowEngineUtil.h"
#include "Dataflow/DataflowFunctionProperty.h"
#include "Dataflow/DataflowGraph.h"
#include "Dataflow/DataflowInputOutput.h"
#include "Dataflow/DataflowInstance.h"
#include "Dataflow/DataflowNode.h"
#include "Dataflow/DataflowNodeFactory.h"
#include "Dataflow/DataflowObject.h"
#include "Dataflow/DataflowSchema.h"
#include "Dataflow/DataflowSubGraph.h"
#include "Dataflow/DataflowSubGraphNodes.h"
#include "Dataflow/DataflowTemplateRegistry.h"
#include "Dataflow/DataflowVariableNodes.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphNode_Comment.h"
#include "EditConditionEvaluator.h"
#include "GameFramework/Actor.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "IAssetTools.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/NamePermissionList.h"
#include "Misc/PackageName.h"
#include "PropertyBagDetails.h"
#include "ScopedTransaction.h"
#include "StructUtils/PropertyBag.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "UObject/Stack.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DataflowScriptingSubsystem)

#define LOCTEXT_NAMESPACE "DataflowScriptingSubsystem"

DEFINE_LOG_CATEGORY_STATIC(LogDataflowScripting, Log, All);

namespace UE::DataflowScripting::Private
{
	namespace ErrorCode
	{
		static const TCHAR* InvalidArgument = TEXT("InvalidArgument");
		static const TCHAR* NotFound = TEXT("NotFound");
		static const TCHAR* ReadOnly = TEXT("ReadOnly");
		static const TCHAR* OperationFailed = TEXT("OperationFailed");
	}

	static const TCHAR* SubGraphNodeTypePrefix = TEXT("SubGraph/");
	static const TCHAR* VariableNodeTypePrefix = TEXT("Variable/");
	static const FName PropertyBagPropertyName(TEXT("PropertyBag"));

	constexpr int32 MaxNamesInErrorMessage = 40;

	/** Raises a script error prefixed with "[Code:Argument]", which Python gets as an exception. */
	void RaiseError(const TCHAR* Code, const TCHAR* Argument, const FString& Message)
	{
		const FString FullMessage = FString::Printf(TEXT("[%s:%s] %s"), Code, Argument, *Message);
		if (FFrame::GetThreadLocalTopStackFrame())
		{
			UKismetSystemLibrary::RaiseScriptError(FullMessage);
		}
		else
		{
			// RaiseScriptError is silent without a script frame, which is the case when called from C++.
			UE_LOGF(LogDataflowScripting, Error, "%ls", *FullMessage);
		}
	}

	FString JoinNames(const TArray<FString>& Names)
	{
		if (Names.IsEmpty())
		{
			return TEXT("(none)");
		}
		if (Names.Num() > MaxNamesInErrorMessage)
		{
			TArray<FString> Truncated(Names.GetData(), MaxNamesInErrorMessage);
			return FString::Join(Truncated, TEXT(", ")) + FString::Printf(TEXT(", ... (%d more)"), Names.Num() - MaxNamesInErrorMessage);
		}
		return FString::Join(Names, TEXT(", "));
	}

	/** Checks that the user could see, and edit if bForWrite, the asset the object is or belongs to in the content browser. */
	bool ValidateAsset(const UObject* Object, const TCHAR* ArgumentName, bool bForWrite)
	{
		// Transient objects (e.g. in tests) have no folder, so the permission lists do not apply to them.
		const UObject* Asset = AssetScriptingUtils::GetOwningAsset(Object);
		if (!Asset)
		{
			return true;
		}
		switch (AssetScriptingUtils::GetAssetAccess(*Asset, bForWrite))
		{
		case AssetScriptingUtils::EAssetAccess::PathNotAllowed:
		case AssetScriptingUtils::EAssetAccess::NotVisible:
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("Asset '%s' is not accessible."), *AssetScriptingUtils::ConvertToVirtualPath(*Asset)));
			return false;
		case AssetScriptingUtils::EAssetAccess::ReadOnly:
			RaiseError(ErrorCode::ReadOnly, ArgumentName, FString::Printf(TEXT("Asset '%s' is read-only."), *AssetScriptingUtils::ConvertToVirtualPath(*Asset)));
			return false;
		default:
			return true;
		}
	}

	bool ValidateDataflow(const UDataflow* Dataflow, bool bForWrite)
	{
		if (!Dataflow)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("Dataflow"), TEXT("Dataflow is null."));
			return false;
		}
		return ValidateAsset(Dataflow, TEXT("Dataflow"), bForWrite);
	}

	/** Loads a Dataflow graph to copy, standalone or embedded in another asset, if the user can see the asset it belongs to. */
	UDataflow* LoadTemplate(const FString& TemplatePath)
	{
		AssetScriptingUtils::EAssetAccess Access;
		UDataflow* Template = AssetScriptingUtils::LoadAccessibleObject<UDataflow>(TemplatePath, &Access);
		if (!Template)
		{
			RaiseError(ErrorCode::NotFound, TEXT("TemplatePath"), Access == AssetScriptingUtils::EAssetAccess::Allowed
				? FString::Printf(TEXT("No Dataflow graph at '%s'."), *TemplatePath)
				: FString::Printf(TEXT("Asset '%s' is not accessible."), *TemplatePath));
		}
		return Template;
	}

	/** Checks a path for a new asset: valid, free, and in a folder the user can write to. Returns the internal package name. */
	bool ValidateNewAssetPath(const FString& AssetPath, FString& OutPackageName)
	{
		FText Reason;
		switch (AssetScriptingUtils::ResolveNewAssetPath(AssetPath, OutPackageName, &Reason))
		{
		case AssetScriptingUtils::ENewAssetPath::Invalid:
			RaiseError(ErrorCode::InvalidArgument, TEXT("AssetPath"), FString::Printf(TEXT("Invalid asset path '%s': %s"), *AssetPath, *Reason.ToString()));
			return false;
		case AssetScriptingUtils::ENewAssetPath::AlreadyExists:
			RaiseError(ErrorCode::InvalidArgument, TEXT("AssetPath"), FString::Printf(TEXT("An asset already exists at '%s'."), *AssetPath));
			return false;
		case AssetScriptingUtils::ENewAssetPath::ReadOnly:
			RaiseError(ErrorCode::ReadOnly, TEXT("AssetPath"), FString::Printf(TEXT("Folder '%s' is read-only."), *FPackageName::GetLongPackagePath(OutPackageName)));
			return false;
		case AssetScriptingUtils::ENewAssetPath::NotVisible:
			RaiseError(ErrorCode::NotFound, TEXT("AssetPath"), FString::Printf(TEXT("Folder '%s' is not accessible."), *FPackageName::GetLongPackagePath(OutPackageName)));
			return false;
		case AssetScriptingUtils::ENewAssetPath::PathNotAllowed:
			RaiseError(ErrorCode::InvalidArgument, TEXT("AssetPath"), FString::Printf(TEXT("Asset path '%s' is not allowed in this editor."), *AssetPath));
			return false;
		default:
			return true;
		}
	}

	/** The graph editor sets the schema of a graph when opening it, so a graph that was never opened has none. */
	const UEdGraphSchema* EnsureSchema(UEdGraph* EdGraph)
	{
		if (!EdGraph->Schema)
		{
			EdGraph->Schema = UDataflowSchema::StaticClass();
		}
		return EdGraph->GetSchema();
	}

	FString GetGraphPath(const UEdGraph* EdGraph)
	{
		const UDataflowSubGraph* SubGraph = Cast<UDataflowSubGraph>(EdGraph);
		return SubGraph ? SubGraph->GetName() : FString();
	}

	UEdGraph* ResolveGraph(UDataflow* Dataflow, const FString& GraphPath, const TCHAR* ArgumentName = TEXT("GraphPath"))
	{
		if (GraphPath.IsEmpty())
		{
			return Dataflow;
		}
		if (UDataflowSubGraph* SubGraph = Dataflow->FindSubGraphByName(FName(*GraphPath)))
		{
			return SubGraph;
		}
		TArray<FString> Names;
		for (const TObjectPtr<UDataflowSubGraph>& SubGraph : Dataflow->GetSubGraphs())
		{
			if (SubGraph)
			{
				Names.Add(SubGraph->GetName());
			}
		}
		RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("No graph '%s'. Use \"\" for the main graph. Sub-graphs: %s."), *GraphPath, *JoinNames(Names)));
		return nullptr;
	}

	UDataflowSubGraph* ResolveSubGraph(UDataflow* Dataflow, const FString& GraphPath, const TCHAR* ArgumentName = TEXT("GraphPath"))
	{
		if (GraphPath.IsEmpty())
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName, TEXT("The main graph is not a sub-graph."));
			return nullptr;
		}
		return Cast<UDataflowSubGraph>(ResolveGraph(Dataflow, GraphPath, ArgumentName));
	}

	/** Name of a node in paths: the Dataflow node name, which an EdNode may not share in older assets. */
	FString GetNodeName(const UEdGraphNode* EdNode)
	{
		if (const UDataflowEdNode* DataflowEdNode = Cast<UDataflowEdNode>(EdNode))
		{
			if (const TSharedPtr<const FDataflowNode> DataflowNode = DataflowEdNode->GetDataflowNode())
			{
				return DataflowNode->GetName().ToString();
			}
		}
		return EdNode->GetName();
	}

	FString GetNodePath(const UEdGraphNode* EdNode)
	{
		const FString GraphPath = GetGraphPath(EdNode->GetGraph());
		return GraphPath.IsEmpty() ? GetNodeName(EdNode) : GraphPath / GetNodeName(EdNode);
	}

	/** Dataflow nodes and comments; other nodes are not part of a Dataflow graph. */
	bool IsListedNode(const UEdGraphNode* EdNode)
	{
		const UDataflowEdNode* DataflowEdNode = Cast<UDataflowEdNode>(EdNode);
		return (DataflowEdNode && DataflowEdNode->GetDataflowNode()) || Cast<UEdGraphNode_Comment>(EdNode);
	}

	UEdGraphNode* FindNode(const UEdGraph* EdGraph, const FString& NodeName)
	{
		for (UEdGraphNode* EdNode : EdGraph->Nodes)
		{
			if (EdNode && IsListedNode(EdNode) && GetNodeName(EdNode) == NodeName)
			{
				return EdNode;
			}
		}
		return nullptr;
	}

	/** Finds a node from its path without raising. Node names can contain "/", so a sub-graph prefix is only taken when it names a sub-graph. */
	UEdGraphNode* FindNodeByPath(UDataflow* Dataflow, const FString& NodePath)
	{
		for (const TObjectPtr<UDataflowSubGraph>& SubGraph : Dataflow->GetSubGraphs())
		{
			const FString Prefix = SubGraph ? SubGraph->GetName() + TEXT("/") : FString();
			if (SubGraph && NodePath.StartsWith(Prefix, ESearchCase::CaseSensitive))
			{
				if (UEdGraphNode* EdNode = FindNode(SubGraph, NodePath.RightChop(Prefix.Len())))
				{
					return EdNode;
				}
			}
		}
		return FindNode(Dataflow, NodePath);
	}

	UEdGraphNode* ResolveNode(UDataflow* Dataflow, const FString& NodePath, const TCHAR* ArgumentName = TEXT("NodePath"))
	{
		if (UEdGraphNode* EdNode = FindNodeByPath(Dataflow, NodePath))
		{
			return EdNode;
		}
		FString GraphPath;
		FString NodeName;
		UEdGraph* EdGraph = Dataflow;
		if (NodePath.Split(TEXT("/"), &GraphPath, &NodeName) && Dataflow->FindSubGraphByName(FName(*GraphPath)))
		{
			EdGraph = Dataflow->FindSubGraphByName(FName(*GraphPath));
		}
		TArray<FString> Names;
		for (const UEdGraphNode* Candidate : EdGraph->Nodes)
		{
			if (Candidate && IsListedNode(Candidate))
			{
				Names.Add(GetNodePath(Candidate));
			}
		}
		RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("No node '%s'. Nodes of graph '%s': %s."), *NodePath, *GetGraphPath(EdGraph), *JoinNames(Names)));
		return nullptr;
	}

	UDataflowEdNode* ResolveDataflowNode(UDataflow* Dataflow, const FString& NodePath, const TCHAR* ArgumentName = TEXT("NodePath"))
	{
		UEdGraphNode* EdNode = ResolveNode(Dataflow, NodePath, ArgumentName);
		UDataflowEdNode* DataflowEdNode = Cast<UDataflowEdNode>(EdNode);
		if (EdNode && !DataflowEdNode)
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName, FString::Printf(TEXT("'%s' is a comment, not a Dataflow node."), *NodePath));
		}
		return DataflowEdNode;
	}

	UEdGraphNode_Comment* ResolveComment(UDataflow* Dataflow, const FString& NodePath)
	{
		UEdGraphNode* EdNode = ResolveNode(Dataflow, NodePath);
		UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(EdNode);
		if (EdNode && !Comment)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("NodePath"), FString::Printf(TEXT("Node '%s' is not a comment."), *NodePath));
		}
		return Comment;
	}

	/**
	 * Finds a pin from its path, "<NodePath>.<PinName>". Node and pin names can contain ".", so every split is tried.
	 * A pass-through pin is both an input and an output of the same name: Direction tells which one, EGPD_MAX takes either.
	 */
	UEdGraphPin* ResolvePin(UDataflow* Dataflow, const FString& PinPath, const TCHAR* ArgumentName, EEdGraphPinDirection Direction = EGPD_MAX)
	{
		UDataflowEdNode* LastNodeFound = nullptr;
		const UEdGraphPin* WrongDirectionPin = nullptr;
		for (int32 DotIndex = 0; DotIndex < PinPath.Len(); ++DotIndex)
		{
			if (PinPath[DotIndex] != TEXT('.'))
			{
				continue;
			}
			if (UDataflowEdNode* EdNode = Cast<UDataflowEdNode>(FindNodeByPath(Dataflow, PinPath.Left(DotIndex))))
			{
				LastNodeFound = EdNode;
				const FName PinName(*PinPath.RightChop(DotIndex + 1));
				if (UEdGraphPin* Pin = EdNode->FindPin(PinName, Direction))
				{
					return Pin;
				}
				WrongDirectionPin = WrongDirectionPin ? WrongDirectionPin : EdNode->FindPin(PinName);
			}
		}
		if (WrongDirectionPin)
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName, FString::Printf(TEXT("'%s' is an %s pin, not an %s pin."), *PinPath,
				WrongDirectionPin->Direction == EGPD_Input ? TEXT("input") : TEXT("output"), Direction == EGPD_Input ? TEXT("input") : TEXT("output")));
		}
		else if (LastNodeFound)
		{
			TArray<FString> Names;
			for (const UEdGraphPin* Pin : LastNodeFound->Pins)
			{
				Names.Add(Pin->PinName.ToString());
			}
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("No pin '%s'. Pins of node '%s': %s."), *PinPath, *GetNodePath(LastNodeFound), *JoinNames(Names)));
		}
		else
		{
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("No node for pin '%s'. A pin path is \"<NodePath>.<PinName>\"."), *PinPath));
		}
		return nullptr;
	}

	FString GetPinPath(const UEdGraphPin* Pin)
	{
		return GetNodePath(Pin->GetOwningNode()) + TEXT(".") + Pin->PinName.ToString();
	}

	const FDataflowConnection* FindConnection(const FDataflowNode& DataflowNode, const UEdGraphPin* Pin)
	{
		if (Pin->Direction == EGPD_Input)
		{
			return DataflowNode.FindInput(Pin->PinName);
		}
		return DataflowNode.FindOutput(Pin->PinName);
	}

	bool ParseDirection(const FString& Direction, bool& bOutIsInput)
	{
		if (Direction.Equals(TEXT("Input"), ESearchCase::IgnoreCase) || Direction.Equals(TEXT("Output"), ESearchCase::IgnoreCase))
		{
			bOutIsInput = Direction.Equals(TEXT("Input"), ESearchCase::IgnoreCase);
			return true;
		}
		RaiseError(ErrorCode::InvalidArgument, TEXT("Direction"), FString::Printf(TEXT("Direction must be \"Input\" or \"Output\", not '%s'."), *Direction));
		return false;
	}

	/** A property bag description for a Dataflow type name, the names pins show. */
	bool MakePropertyDesc(const FString& Name, const FString& DataType, FPropertyBagPropertyDesc& OutDesc)
	{
		OutDesc = UE::Dataflow::Type::GetPropertyBagPropertyDescFromDataflowType(FName(*Name), FName(*DataType));
		if (OutDesc.ValueType == EPropertyBagPropertyType::None || OutDesc.ValueType == EPropertyBagPropertyType::Count)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("DataType"), FString::Printf(
				TEXT("Unknown data type '%s'. Use the type of a pin, e.g. \"float\", \"int32\", \"FVector\", \"TObjectPtr<UStaticMesh>\" or \"TArray<int32>\"."), *DataType));
			return false;
		}
		return true;
	}

	FString GetDataTypeName(const FPropertyBagPropertyDesc& Desc)
	{
		return Desc.CachedProperty ? FDataflowConnection::GetTypeNameFromProperty(Desc.CachedProperty).ToString() : FString();
	}

	const FPropertyBagPropertyDesc* ResolveVariable(const UDataflow* Dataflow, const FString& VariableName)
	{
		const FPropertyBagPropertyDesc* Desc = Dataflow->Variables.FindPropertyDescByName(FName(*VariableName));
		if (!Desc)
		{
			TArray<FString> Names;
			if (const UPropertyBag* Bag = Dataflow->Variables.GetPropertyBagStruct())
			{
				for (const FPropertyBagPropertyDesc& Candidate : Bag->GetPropertyDescs())
				{
					Names.Add(Candidate.Name.ToString());
				}
			}
			RaiseError(ErrorCode::NotFound, TEXT("VariableName"), FString::Printf(TEXT("No variable '%s'. Variables: %s."), *VariableName, *JoinNames(Names)));
		}
		return Desc;
	}

	/** A one-property bag holding a variable value, as FEditAssetUtils::SetVariableValue takes it. */
	bool MakeVariableValueBag(const FPropertyBagPropertyDesc& Desc, const FString& Value, FInstancedPropertyBag& OutBag)
	{
		FPropertyBagPropertyDesc ValueDesc(Desc);
		ValueDesc.ID.Invalidate();
		OutBag.AddProperties({ ValueDesc });
		if (OutBag.SetValueSerializedString(Desc.Name, AssetScriptingUtils::ConvertToInternalPathsInText(Value)) != EPropertyBagResult::Success)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("DefaultValue"), FString::Printf(TEXT("'%s' is not a valid %s value."), *Value, *GetDataTypeName(Desc)));
			return false;
		}
		return true;
	}

	TSharedPtr<UE::Dataflow::FEngineContext> MakeEngineContext(UDataflow* Dataflow)
	{
		// An embedded graph's outer is its asset, which holds the per-asset overrides
		UObject* const Outer = Dataflow->GetOuter();
		UObject* const Owner = UE::Dataflow::InstanceUtils::GetDataflowInterfaceFromObject(Outer) ? Outer : Dataflow;
		return MakeShared<UE::Dataflow::FEngineContext>(Owner);
	}

	/** Notifies a node of property changes as the details panel does, which updates the pins depending on them. */
	void NotifyPropertiesChanged(UDataflow* Dataflow, UDataflowEdNode* EdNode, TConstArrayView<const FProperty*> Properties)
	{
		TSharedPtr<UE::Dataflow::FEngineContext> Context = MakeEngineContext(Dataflow);
		UE::Dataflow::FTimestamp LastNodeTimestamp = UE::Dataflow::FTimestamp::Invalid;
		for (const FProperty* Property : Properties)
		{
			FDataflowEditorCommands::OnPropertyValueChanged(Dataflow, Context, LastNodeTimestamp,
				FPropertyChangedEvent(const_cast<FProperty*>(Property), EPropertyChangeType::ValueSet), TSet<TObjectPtr<UDataflowEdNode>>{ EdNode });
		}
		Dataflow->RefreshEdNode(EdNode);
	}

	/** The property bag holding the pins of a sub-graph input or output node. */
	FInstancedPropertyBag* GetBindingPropertyBag(FDataflowNode& DataflowNode, const FStructProperty*& OutProperty)
	{
		OutProperty = CastField<FStructProperty>(DataflowNode.TypedScriptStruct()->FindPropertyByName(PropertyBagPropertyName));
		if (OutProperty && OutProperty->Struct == FInstancedPropertyBag::StaticStruct())
		{
			return OutProperty->ContainerPtrToValuePtr<FInstancedPropertyBag>(&DataflowNode);
		}
		return nullptr;
	}

	template<typename NodeType>
	UDataflowEdNode* FindSubGraphNodeOfType(const UDataflowSubGraph* SubGraph)
	{
		for (UEdGraphNode* EdNode : SubGraph->Nodes)
		{
			if (UDataflowEdNode* DataflowEdNode = Cast<UDataflowEdNode>(EdNode))
			{
				if (const TSharedPtr<FDataflowNode> DataflowNode = DataflowEdNode->GetDataflowNode(); DataflowNode && DataflowNode->AsType<NodeType>())
				{
					return DataflowEdNode;
				}
			}
		}
		return nullptr;
	}

	UDataflowEdNode* FindSubGraphInputNode(const UDataflowSubGraph* SubGraph)
	{
		return FindSubGraphNodeOfType<FDataflowSubGraphInputNode>(SubGraph);
	}

	UDataflowEdNode* FindSubGraphOutputNode(const UDataflowSubGraph* SubGraph)
	{
		return FindSubGraphNodeOfType<FDataflowSubGraphOutputNode>(SubGraph);
	}

	/** A binding of the signature of a sub-graph: a property of the bag of its input or output node. */
	struct FGraphBinding
	{
		UDataflowEdNode* TerminalEdNode = nullptr;
		FInstancedPropertyBag* Bag = nullptr;
		const FStructProperty* BagProperty = nullptr;
	};

	/** Finds a binding on the input node of a sub-graph, then on its output node. Raises and returns false when there is none. */
	bool ResolveGraphBinding(UDataflowSubGraph* SubGraph, const FString& GraphPath, const FString& BindingName, FGraphBinding& OutBinding)
	{
		for (UDataflowEdNode* TerminalEdNode : { FindSubGraphInputNode(SubGraph), FindSubGraphOutputNode(SubGraph) })
		{
			const TSharedPtr<FDataflowNode> TerminalNode = TerminalEdNode ? TerminalEdNode->GetDataflowNode() : nullptr;
			const FStructProperty* BagProperty = nullptr;
			FInstancedPropertyBag* Bag = TerminalNode ? GetBindingPropertyBag(*TerminalNode, BagProperty) : nullptr;
			if (Bag && Bag->FindPropertyDescByName(FName(*BindingName)))
			{
				OutBinding = { TerminalEdNode, Bag, BagProperty };
				return true;
			}
		}
		RaiseError(ErrorCode::NotFound, TEXT("BindingName"), FString::Printf(TEXT("Sub-graph '%s' has no binding '%s'."), *GraphPath, *BindingName));
		return false;
	}

	/**
	 * Imports exported text into a fresh value, so that the fields it leaves out are reset as when it was exported
	 * (a struct's fields equal to the struct defaults are left out).
	 */
	bool ImportPropertyText(const FProperty* Property, void* Value, const FString& Text)
	{
		return Property->ImportText_Direct(*AssetScriptingUtils::ConvertToInternalPathsInText(Text), Value, nullptr, PPF_None) != nullptr;
	}

	/** Checks the assets a value references against the reference rules of Dataflow, as the editor does for its pickers. */
	bool ValidateValueReferences(const UObject* ReferencingAsset, const FProperty* Property, const void* ValuePtr, const FString& PropertyName)
	{
		FText FailureReason;
		FAssetData RefusedAsset;
		if (Property && !AssetScriptingUtils::PassesAssetReferenceFilter(ReferencingAsset, *Property, ValuePtr, &FailureReason, &RefusedAsset))
		{
			RaiseError(ErrorCode::InvalidArgument, *PropertyName, FString::Printf(TEXT("Cannot reference '%s': %s"),
				*AssetScriptingUtils::ConvertToVirtualPath(RefusedAsset.PackageName.ToString()), *FailureReason.ToString()));
			return false;
		}
		return true;
	}

	/** Checks the assets the value of a bag property references, as ValidateReferences does. */
	bool ValidateBagReferences(const UObject* ReferencingAsset, const FInstancedPropertyBag& Bag, FName Name, const FString& ArgumentName)
	{
		const FPropertyBagPropertyDesc* Desc = Bag.FindPropertyDescByName(Name);
		const void* Container = Bag.GetValue().GetMemory();
		return !Desc || !Desc->CachedProperty || !Container
			|| ValidateValueReferences(ReferencingAsset, Desc->CachedProperty, Desc->CachedProperty->ContainerPtrToValuePtr<void>(Container), ArgumentName);
	}

	TArray<const FProperty*> GetEditableProperties(const UScriptStruct* NodeStruct)
	{
		TArray<const FProperty*> Properties;
		for (TFieldIterator<const FProperty> It(NodeStruct, EFieldIteratorFlags::IncludeSuper); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_Edit) && !It->HasAnyPropertyFlags(CPF_Deprecated))
			{
				Properties.Add(*It);
			}
		}
		return Properties;
	}

	/** The Dataflow data of an asset generated by a Dataflow graph (or of its Dataflow attachment). Raises and returns null for another asset. */
	FDataflowInstance* ResolveInstance(UObject* Asset, bool bForWrite)
	{
		IDataflowInstanceInterface* Interface = Asset ? UE::Dataflow::InstanceUtils::GetDataflowInterfaceFromObject(Asset) : nullptr;
		if (!Interface)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("Asset"), FString::Printf(TEXT("'%s' is not generated by a Dataflow graph. See ListDataflowAssetClasses."), Asset ? *Asset->GetPathName() : TEXT("None")));
			return nullptr;
		}
		return ValidateAsset(Asset, TEXT("Asset"), bForWrite) ? &Interface->GetDataflowInstance() : nullptr;
	}

	/** The Blueprint a Dataflow graph is previewed with, null if none */
	UBlueprint* GetPreviewBlueprint(const UDataflow* Dataflow)
	{
		const UBlueprintGeneratedClass* GeneratedClass = Dataflow ? Cast<UBlueprintGeneratedClass>(Dataflow->PreviewBlueprintClass.Get()) : nullptr;
		return GeneratedClass ? Cast<UBlueprint>(GeneratedClass->ClassGeneratedBy) : nullptr;
	}

	/** The preview Blueprint variables an asset can set, as the Dataflow editor preview scene lists them (public ones only) */
	TArray<const FBPVariableDescription*> GetPreviewVariables(const UBlueprint* Blueprint)
	{
		TArray<const FBPVariableDescription*> Variables;
		if (Blueprint && Blueprint->GeneratedClass)
		{
			for (const FBPVariableDescription& Variable : Blueprint->NewVariables)
			{
				const bool bIsPrivate = Variable.HasMetaData(TEXT("BlueprintPrivate")) && Variable.GetMetaData(TEXT("BlueprintPrivate")) == TEXT("true");
				if (!bIsPrivate && Blueprint->GeneratedClass->FindPropertyByName(Variable.VarName))
				{
					Variables.Add(&Variable);
				}
			}
		}
		return Variables;
	}

	/** A preview Blueprint variable by name, for an asset. Raises and returns null when there is none. */
	const FBPVariableDescription* ResolvePreviewVariable(const FDataflowInstance& Instance, const FString& VariableName, const UBlueprint*& OutBlueprint)
	{
		OutBlueprint = GetPreviewBlueprint(Instance.GetDataflowAsset());
		if (!OutBlueprint)
		{
			RaiseError(ErrorCode::NotFound, TEXT("VariableName"), TEXT("The Dataflow graph of the asset has no preview Blueprint. See SetPreviewBlueprint."));
			return nullptr;
		}
		TArray<FString> Names;
		for (const FBPVariableDescription* Variable : GetPreviewVariables(OutBlueprint))
		{
			if (Variable->VarName.ToString() == VariableName)
			{
				return Variable;
			}
			Names.Add(Variable->VarName.ToString());
		}
		RaiseError(ErrorCode::NotFound, TEXT("VariableName"), FString::Printf(TEXT("The preview Blueprint '%s' has no public variable '%s'. Variables: %s."), *OutBlueprint->GetPathName(), *VariableName, *JoinNames(Names)));
		return nullptr;
	}

	/**
	 * Exports against a fresh value, the one ImportPropertyText starts from: without it, a struct's fields are compared
	 * with zero, so that e.g. an empty string field whose struct default is not empty would be left out and lost on import.
	 */
	FString ExportPropertyValue(const FProperty* Property, const void* Container)
	{
		const FDefaultConstructedPropertyElement Defaults(Property);
		FString Value;
		Property->ExportTextItem_Direct(Value, Property->ContainerPtrToValuePtr<void>(Container), Defaults.GetObjAddress(), nullptr, PPF_None);
		return AssetScriptingUtils::ConvertToVirtualPathsInText(Value);
	}

	/** The factory parameters of a registered node type. Raises and returns null for an unknown type. */
	/** Sub-graph calls and variable getters are listed and added as "SubGraph/<Name>" and "Variable/<Name>", which tell what they call or read. */
	const TCHAR* GetNodeTypePrefix(FName TypeName)
	{
		if (TypeName == FDataflowCallSubGraphNode::StaticType())
		{
			return SubGraphNodeTypePrefix;
		}
		if (TypeName == FGetDataflowVariableNode::StaticType())
		{
			return VariableNodeTypePrefix;
		}
		return nullptr;
	}

	const UE::Dataflow::FFactoryParameters* ResolveRegisteredNodeType(const FString& NodeType, const TCHAR* ArgumentName)
	{
		const UE::Dataflow::FFactoryParameters& Parameters = UE::Dataflow::FNodeFactory::GetInstance()->GetParameters(FName(*NodeType));
		// The factory answers an unknown type with the parameters of another one
		if (!Parameters.IsValid() || Parameters.TypeName != FName(*NodeType))
		{
			RaiseError(ErrorCode::NotFound, ArgumentName, FString::Printf(TEXT("Unknown node type '%s'. See ListNodeTypes."), *NodeType));
			return nullptr;
		}
		return &Parameters;
	}

	FString GetNodeType(const UDataflow* Dataflow, const FDataflowNode& DataflowNode)
	{
		if (const FDataflowCallSubGraphNode* CallNode = DataflowNode.AsType<const FDataflowCallSubGraphNode>())
		{
			if (const UDataflowSubGraph* SubGraph = Dataflow->FindSubGraphByGuid(CallNode->GetSubGraphGuid()))
			{
				return SubGraphNodeTypePrefix + SubGraph->GetName();
			}
		}
		if (const FGetDataflowVariableNode* VariableNode = DataflowNode.AsType<const FGetDataflowVariableNode>())
		{
			return VariableNodeTypePrefix + VariableNode->GetVariableName().ToString();
		}
		return DataflowNode.GetType().ToString();
	}

	FDataflowPinInfo MakePinInfo(const FDataflowNode& DataflowNode, const UEdGraphPin* Pin)
	{
		FDataflowPinInfo Info;
		Info.Path = GetPinPath(Pin);
		Info.Name = Pin->PinName.ToString();
		Info.Direction = Pin->Direction == EGPD_Input ? TEXT("Input") : TEXT("Output");
		if (const FDataflowConnection* Connection = FindConnection(DataflowNode, Pin))
		{
			Info.DataType = Connection->GetType().ToString();
		}
		for (const UEdGraphPin* LinkedPin : Pin->LinkedTo)
		{
			if (LinkedPin && LinkedPin->GetOwningNodeUnchecked())
			{
				Info.LinkedPinPaths.Add(GetPinPath(LinkedPin));
			}
		}
		return Info;
	}

	FDataflowNodeInfo MakeNodeInfo(const UDataflow* Dataflow, const UEdGraphNode* EdNode)
	{
		FDataflowNodeInfo Info;
		Info.Path = GetNodePath(EdNode);
		Info.Name = GetNodeName(EdNode);
		Info.GraphPath = GetGraphPath(EdNode->GetGraph());
		Info.Position = FVector2D(EdNode->NodePosX, EdNode->NodePosY);

		if (const UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(EdNode))
		{
			Info.bIsComment = true;
			Info.DisplayName = Comment->NodeComment;
			Info.Comment = Comment->NodeComment;
			Info.CommentSize = FVector2D(Comment->NodeWidth, Comment->NodeHeight);
			Info.CommentColor = Comment->CommentColor;
			Info.CommentFontSize = Comment->FontSize;
			Info.bCommentShowBubble = Comment->bCommentBubbleVisible_InDetailsPanel;
			Info.bCommentColorBubble = Comment->bColorCommentBubble;
			Info.bCommentMovesNodes = Comment->MoveMode == ECommentBoxMode::GroupMovement;
			return Info;
		}

		const UDataflowEdNode* DataflowEdNode = Cast<UDataflowEdNode>(EdNode);
		const TSharedPtr<const FDataflowNode> DataflowNode = DataflowEdNode ? DataflowEdNode->GetDataflowNode() : nullptr;
		if (!DataflowNode)
		{
			return Info;
		}

		Info.DisplayName = DataflowNode->GetDisplayName().ToString();
		Info.Category = DataflowNode->GetCategory().ToString();
		Info.NodeType = GetNodeType(Dataflow, *DataflowNode);
		Info.bCanAddPins = DataflowNode->CanAddPin();
		Info.bCanRemovePins = DataflowNode->CanRemovePin();
		if (const FDataflowCallSubGraphNode* CallNode = DataflowNode->AsType<const FDataflowCallSubGraphNode>())
		{
			if (const UDataflowSubGraph* SubGraph = Dataflow->FindSubGraphByGuid(CallNode->GetSubGraphGuid()))
			{
				Info.SubGraphPath = SubGraph->GetName();
			}
		}

		const UE::Dataflow::FFactoryParameters& Parameters = UE::Dataflow::FNodeFactory::GetInstance()->GetParameters(DataflowNode->GetType());
		const FDataflowNode* DefaultNode = Parameters.DefaultNodeObject.Get();
		for (const FProperty* Property : GetEditableProperties(DataflowNode->TypedScriptStruct()))
		{
			FDataflowPropertyInfo& PropertyInfo = Info.Properties.AddDefaulted_GetRef();
			PropertyInfo.Name = Property->GetName();
			PropertyInfo.Type = Property->GetCPPType();
			PropertyInfo.Value = ExportPropertyValue(Property, DataflowNode.Get());
			PropertyInfo.bIsModified = !DefaultNode || DefaultNode->TypedScriptStruct() != DataflowNode->TypedScriptStruct() || ExportPropertyValue(Property, DefaultNode) != PropertyInfo.Value;
			PropertyInfo.bIsReadOnly = Property->HasAnyPropertyFlags(CPF_EditConst);
		}

		for (const UEdGraphPin* Pin : EdNode->Pins)
		{
			if (Pin)
			{
				Info.Pins.Add(MakePinInfo(*DataflowNode, Pin));
			}
		}
		return Info;
	}

	FDataflowNodeInfo MakeNodeInfo(const UDataflow* Dataflow, const UEdGraph* EdGraph, const FString& NodeName)
	{
		const UEdGraphNode* EdNode = FindNode(EdGraph, NodeName);
		return EdNode ? MakeNodeInfo(Dataflow, EdNode) : FDataflowNodeInfo();
	}

	/** Finds a node function (a details panel button) by name, or collects the names of all of them when none matches. */
	const FStructProperty* FindFunctionProperty(const FDataflowNode& DataflowNode, const FString& FunctionName, TArray<FString>& OutFunctionNames)
	{
		for (TFieldIterator<const FStructProperty> It(DataflowNode.TypedScriptStruct()); It; ++It)
		{
			if (It->HasAnyPropertyFlags(CPF_Edit) && It->Struct->IsChildOf(FDataflowFunctionProperty::StaticStruct()))
			{
				if (It->GetName() == FunctionName)
				{
					return *It;
				}
				OutFunctionNames.Add(It->GetName());
			}
		}
		return nullptr;
	}

	/** Links two pins through the graph schema, as the graph editor does. */
	bool Link(UEdGraphPin* OutputPin, UEdGraphPin* InputPin, const TCHAR* ArgumentName)
	{
		UEdGraphNode* OutputNode = OutputPin->GetOwningNode();
		UEdGraphNode* InputNode = InputPin->GetOwningNode();
		if (OutputNode->GetGraph() != InputNode->GetGraph())
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName, TEXT("Both pins must be in the same graph."));
			return false;
		}
		const UEdGraphSchema* Schema = EnsureSchema(OutputNode->GetGraph());
		const FPinConnectionResponse Response = Schema->CanCreateConnection(OutputPin, InputPin);
		if (Response.Response == CONNECT_RESPONSE_DISALLOW)
		{
			RaiseError(ErrorCode::InvalidArgument, ArgumentName, FString::Printf(TEXT("Cannot link '%s' to '%s': %s"), *GetPinPath(OutputPin), *GetPinPath(InputPin), *Response.Message.ToString()));
			return false;
		}
		if (!Schema->TryCreateConnection(OutputPin, InputPin))
		{
			RaiseError(ErrorCode::OperationFailed, ArgumentName, FString::Printf(TEXT("Failed to link '%s' to '%s'."), *GetPinPath(OutputPin), *GetPinPath(InputPin)));
			return false;
		}
		return true;
	}
}


void UDataflowScriptingSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	ToolsetRegistration = MakeUnique<UE::Toolset::FToolsetRegistration>(StaticClass());
}

void UDataflowScriptingSubsystem::Deinitialize()
{
	ToolsetRegistration.Reset();
	Super::Deinitialize();
}

UObject* UDataflowScriptingSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UDataflowScriptingSubsystem>() : nullptr;
}

UDataflow* UDataflowScriptingSubsystem::CreateDataflow(const FString& AssetPath)
{
	using namespace UE::DataflowScripting::Private;

	FString PackageName;
	if (!ValidateNewAssetPath(AssetPath, PackageName))
	{
		return nullptr;
	}

	UDataflow* Dataflow = Cast<UDataflow>(IAssetTools::Get().CreateAsset(FPackageName::GetLongPackageAssetName(PackageName), FPackageName::GetLongPackagePath(PackageName), UDataflow::StaticClass(), nullptr));
	if (!Dataflow)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("AssetPath"), FString::Printf(TEXT("Failed to create a Dataflow asset at '%s'."), *AssetPath));
	}
	return Dataflow;
}

UObject* UDataflowScriptingSubsystem::CreateAssetWithDataflow(UClass* AssetClass, const FString& AssetPath, const FString& TemplatePath)
{
	using namespace UE::DataflowScripting::Private;

	const UE::Dataflow::InstanceUtils::EDataflowSupport Support = UE::Dataflow::InstanceUtils::GetDataflowSupport(AssetClass);
	if (Support == UE::Dataflow::InstanceUtils::EDataflowSupport::Attachment)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("AssetClass"), FString::Printf(TEXT("'%s' assets are not created from a Dataflow graph: give an existing one a graph with SetDataflowFromTemplate."), AssetClass ? *AssetClass->GetName() : TEXT("None")));
		return nullptr;
	}
	if (Support != UE::Dataflow::InstanceUtils::EDataflowSupport::Native || AssetClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
	{
		TArray<FString> Names;
		for (const FDataflowAssetClassInfo& Candidate : ListDataflowAssetClasses())
		{
			if (Candidate.bCanCreate)
			{
				Names.Add(Candidate.Class->GetName());
			}
		}
		RaiseError(ErrorCode::InvalidArgument, TEXT("AssetClass"), FString::Printf(TEXT("'%s' is not generated by a Dataflow graph. Classes: %s."), AssetClass ? *AssetClass->GetName() : TEXT("None"), *JoinNames(Names)));
		return nullptr;
	}

	FString PackageName;
	if (!ValidateNewAssetPath(AssetPath, PackageName))
	{
		return nullptr;
	}

	FString TemplateObjectPath;
	if (!TemplatePath.IsEmpty())
	{
		const UDataflow* Template = LoadTemplate(TemplatePath);
		if (!Template)
		{
			return nullptr;
		}
		TemplateObjectPath = Template->GetPathName();
	}

	UPackage* Package = CreatePackage(*PackageName);
	UObject* Asset = UE::DataflowAssetDefinitionHelpers::FactoryCreateNew(AssetClass, Package, FName(FPackageName::GetLongPackageAssetName(PackageName)),
		RF_Public | RF_Standalone | RF_Transactional, &TemplateObjectPath, /* bEmbedDataflow */ true, /* AssetPrefix */ nullptr);
	if (!Asset)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("AssetPath"), FString::Printf(TEXT("Failed to create a %s at '%s'."), *AssetClass->GetName(), *AssetPath));
		return nullptr;
	}
	FAssetRegistryModule::AssetCreated(Asset);
	Asset->MarkPackageDirty();
	return Asset;
}

TArray<FDataflowAssetClassInfo> UDataflowScriptingSubsystem::ListDataflowAssetClasses()
{
	using namespace UE::Dataflow::InstanceUtils;

	TArray<FDataflowAssetClassInfo> Classes;
	for (UClass* Class : GetClassesSupportingDataflow())
	{
		Classes.Add({ Class, GetDataflowSupport(Class) == EDataflowSupport::Native });
	}
	Classes.Sort([](const FDataflowAssetClassInfo& A, const FDataflowAssetClassInfo& B) { return A.Class->GetName() < B.Class->GetName(); });
	return Classes;
}

TArray<FDataflowTemplateInfo> UDataflowScriptingSubsystem::ListDataflowTemplates(UClass* AssetClass)
{
	using namespace UE::DataflowScripting::Private;

	TArray<FDataflowTemplateInfo> Templates;
	if (!AssetClass)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("AssetClass"), TEXT("AssetClass is null."));
		return Templates;
	}
	for (const FDataflowTemplateOption& Option : FDataflowTemplateRegistry::Get().GetTemplateOptions(AssetClass, /* bAddDefaultBlankOption */ false))
	{
		const FString TemplatePath = Option.TemplateId.ToString();
		const FAssetData AssetData = IAssetRegistry::GetChecked().GetAssetByObjectPath(FSoftObjectPath(TemplatePath));
		if (!AssetData.IsValid() || IAssetTools::Get().IsAssetVisible(AssetData))
		{
			Templates.Add({ TemplatePath, Option.DisplayName.ToString(), Option.Tooltip.ToString() });
		}
	}
	return Templates;
}

UDataflow* UDataflowScriptingSubsystem::SetDataflowFromTemplate(UObject* Asset, const FString& TemplatePath)
{
	using namespace UE::DataflowScripting::Private;

	// An asset of a class the graph is attached to may not have the attachment yet: SetDataflowAssetOnObject adds it
	if (!Asset || UE::Dataflow::InstanceUtils::GetDataflowSupport(Asset->GetClass()) == UE::Dataflow::InstanceUtils::EDataflowSupport::None)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Asset"), FString::Printf(TEXT("'%s' cannot have a Dataflow graph. See ListDataflowAssetClasses."), Asset ? *Asset->GetPathName() : TEXT("None")));
		return nullptr;
	}
	if (!ValidateAsset(Asset, TEXT("Asset"), /* bForWrite */ true))
	{
		return nullptr;
	}

	UDataflow* Template = nullptr;
	if (!TemplatePath.IsEmpty())
	{
		Template = LoadTemplate(TemplatePath);
		if (!Template)
		{
			return nullptr;
		}
	}

	// As the template picker of the asset definition: a name of its own keeps the previous graph alive for undo
	FScopedTransaction Transaction(LOCTEXT("SetDataflowFromTemplate", "Set Dataflow From Template"));
	Asset->Modify();
	const FName DesiredName = TEXT("EmbeddedDataflow");
	const FName EmbeddedName = StaticFindObjectFast(UDataflow::StaticClass(), Asset, DesiredName) ? MakeUniqueObjectName(Asset, UDataflow::StaticClass(), DesiredName) : DesiredName;
	UDataflow* Embedded = Template
		? DuplicateObject<UDataflow>(Template, Asset, EmbeddedName)
		: NewObject<UDataflow>(Asset, UDataflow::StaticClass(), EmbeddedName, RF_Transactional);
	if (Template)
	{
		Embedded->ClearFlags(RF_Public | RF_Standalone);
		Embedded->SetFlags(RF_Transactional);
	}
	if (!UE::Dataflow::InstanceUtils::SetDataflowAssetOnObject(Embedded, Asset))
	{
		Transaction.Cancel();
		RaiseError(ErrorCode::OperationFailed, TEXT("Asset"), FString::Printf(TEXT("Failed to give '%s' a Dataflow graph."), *Asset->GetPathName()));
		return nullptr;
	}
	Asset->MarkPackageDirty();
	return Embedded;
}

void UDataflowScriptingSubsystem::SetPreviewBlueprint(UDataflow* Dataflow, UClass* BlueprintClass)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return;
	}
	if (BlueprintClass && (!BlueprintClass->IsChildOf(AActor::StaticClass()) || !Cast<UBlueprintGeneratedClass>(BlueprintClass)))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("BlueprintClass"), FString::Printf(TEXT("'%s' is not a Blueprint actor class."), *BlueprintClass->GetPathName()));
		return;
	}
	if (BlueprintClass && !ValidateAsset(BlueprintClass->ClassGeneratedBy, TEXT("BlueprintClass"), /* bForWrite */ false))
	{
		return;
	}
	// As the value setters, only references to assets are filtered
	const UObject* Blueprint = BlueprintClass ? AssetScriptingUtils::GetOwningAsset(BlueprintClass->ClassGeneratedBy) : nullptr;
	FText FailureReason;
	if (Blueprint && !AssetScriptingUtils::PassesAssetReferenceFilter(Dataflow, FAssetData(Blueprint), &FailureReason))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("BlueprintClass"), FString::Printf(TEXT("Cannot reference '%s': %s"),
			*AssetScriptingUtils::ConvertToVirtualPath(*Blueprint), *FailureReason.ToString()));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetPreviewBlueprint", "Set Dataflow Preview Blueprint"));
	Dataflow->Modify();
	Dataflow->PreviewBlueprintClass = BlueprintClass;
	Dataflow->MarkPackageDirty();
}

FDataflowInstanceInfo UDataflowScriptingSubsystem::GetDataflowInstanceInfo(UObject* Asset)
{
	using namespace UE::DataflowScripting::Private;

	FDataflowInstanceInfo Info;
	const FDataflowInstance* Instance = ResolveInstance(Asset, /* bForWrite */ false);
	if (!Instance)
	{
		return Info;
	}
	Info.Terminal = Instance->GetDataflowTerminal().ToString();

	const FDataflowVariableOverrides& Overrides = Instance->GetVariableOverrides();
	if (const UPropertyBag* Bag = Overrides.GetVariables().GetPropertyBagStruct())
	{
		for (const FPropertyBagPropertyDesc& Desc : Bag->GetPropertyDescs())
		{
			if (Overrides.IsVariableOverridden(Desc.Name))
			{
				const TValueOrError<FString, EPropertyBagResult> Value = Overrides.GetVariables().GetValueSerializedString(Desc.Name);
				Info.VariableOverrides.Add({ Desc.Name.ToString(), GetDataTypeName(Desc), Value.HasValue() ? AssetScriptingUtils::ConvertToVirtualPathsInText(Value.GetValue()) : FString() });
			}
		}
	}

	// The preview variables are stored by Blueprint variable GUID, which survives renames, and listed by name
	const FInstancedPropertyBag& PreviewValues = Instance->GetPreviewBlueprintVariableOverrides();
	for (const FBPVariableDescription* Variable : GetPreviewVariables(GetPreviewBlueprint(Instance->GetDataflowAsset())))
	{
		const FName Key(Variable->VarGuid.ToString());
		if (const FPropertyBagPropertyDesc* Desc = PreviewValues.FindPropertyDescByName(Key))
		{
			const TValueOrError<FString, EPropertyBagResult> Value = PreviewValues.GetValueSerializedString(Key);
			Info.PreviewVariables.Add({ Variable->VarName.ToString(), Desc->CachedProperty ? Desc->CachedProperty->GetCPPType() : FString(), Value.HasValue() ? AssetScriptingUtils::ConvertToVirtualPathsInText(Value.GetValue()) : FString() });
		}
	}
	return Info;
}

void UDataflowScriptingSubsystem::SetDataflowTerminal(UObject* Asset, const FString& NodeName)
{
	using namespace UE::DataflowScripting::Private;

	FDataflowInstance* Instance = ResolveInstance(Asset, /* bForWrite */ true);
	if (!Instance)
	{
		return;
	}
	const UDataflow* Dataflow = Instance->GetDataflowAsset();
	const TSharedPtr<const UE::Dataflow::FGraph> Graph = Dataflow ? Dataflow->GetDataflow() : nullptr;
	const TSharedPtr<const FDataflowNode> Node = Graph ? Graph->FindBaseNode(FName(*NodeName)) : nullptr;
	if (!Node || !Node->IsTerminal())
	{
		RaiseError(ErrorCode::NotFound, TEXT("NodeName"), FString::Printf(TEXT("The Dataflow graph of the asset has no terminal node '%s'."), *NodeName));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetDataflowTerminal", "Set Dataflow Terminal"));
	Asset->Modify();
	Instance->SetDataflowTerminal(FName(*NodeName));
	Asset->MarkPackageDirty();
}

void UDataflowScriptingSubsystem::SetVariableOverride(UObject* Asset, const FString& VariableName, const FString& Value)
{
	using namespace UE::DataflowScripting::Private;

	FDataflowInstance* Instance = ResolveInstance(Asset, /* bForWrite */ true);
	if (!Instance)
	{
		return;
	}
	FDataflowVariableOverrides& Overrides = Instance->GetVariableOverrides();
	if (!Overrides.HasVariable(FName(*VariableName)))
	{
		// The overrides follow the graph variables, which a script can have just added
		Overrides.SyncVariables();
	}
	if (!Overrides.HasVariable(FName(*VariableName)))
	{
		RaiseError(ErrorCode::NotFound, TEXT("VariableName"), FString::Printf(TEXT("The Dataflow graph of the asset has no variable '%s'."), *VariableName));
		return;
	}

	// Imported into a copy first, as a value that fails to import can still change part of the bag (e.g. some array elements)
	FInstancedPropertyBag CheckedValue = Overrides.GetVariables();
	if (CheckedValue.SetValueSerializedString(FName(*VariableName), AssetScriptingUtils::ConvertToInternalPathsInText(Value)) != EPropertyBagResult::Success)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Value"), FString::Printf(TEXT("'%s' is not a valid value for variable '%s'."), *Value, *VariableName));
		return;
	}
	if (!ValidateBagReferences(Asset, CheckedValue, FName(*VariableName), TEXT("Value")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetVariableOverride", "Override Dataflow Variable"));
	Asset->Modify();
	if (!Overrides.OverrideVariableFromString(FName(*VariableName), AssetScriptingUtils::ConvertToInternalPathsInText(Value)))
	{
		Transaction.Cancel();
		RaiseError(ErrorCode::InvalidArgument, TEXT("Value"), FString::Printf(TEXT("'%s' is not a valid value for variable '%s'."), *Value, *VariableName));
		return;
	}
	Asset->MarkPackageDirty();
}

void UDataflowScriptingSubsystem::ClearVariableOverride(UObject* Asset, const FString& VariableName)
{
	using namespace UE::DataflowScripting::Private;

	FDataflowInstance* Instance = ResolveInstance(Asset, /* bForWrite */ true);
	if (!Instance)
	{
		return;
	}
	if (!Instance->GetVariableOverrides().IsVariableOverridden(FName(*VariableName)))
	{
		RaiseError(ErrorCode::NotFound, TEXT("VariableName"), FString::Printf(TEXT("The asset does not override variable '%s'."), *VariableName));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("ClearVariableOverride", "Clear Dataflow Variable Override"));
	Asset->Modify();
	Instance->GetVariableOverrides().ClearVariableOverride(FName(*VariableName));
	Asset->MarkPackageDirty();
}

void UDataflowScriptingSubsystem::SetPreviewVariable(UObject* Asset, const FString& VariableName, const FString& Value)
{
	using namespace UE::DataflowScripting::Private;

	FDataflowInstance* Instance = ResolveInstance(Asset, /* bForWrite */ true);
	const UBlueprint* Blueprint = nullptr;
	const FBPVariableDescription* Variable = Instance ? ResolvePreviewVariable(*Instance, VariableName, Blueprint) : nullptr;
	if (!Variable)
	{
		return;
	}
	const FProperty* Property = Blueprint->GeneratedClass->FindPropertyByName(Variable->VarName);

	// Imported into a copy first, so that an invalid value changes nothing. As in the preview scene, values are keyed by
	// variable GUID, and a new one starts from the Blueprint default.
	const FName Key(Variable->VarGuid.ToString());
	FInstancedPropertyBag PreviewValues = Instance->GetPreviewBlueprintVariableOverrides();
	if (!PreviewValues.FindPropertyDescByName(Key))
	{
		PreviewValues.AddProperty(Key, Property);
		PreviewValues.SetValue(Key, Property, Blueprint->GeneratedClass->GetDefaultObject());
	}
	if (PreviewValues.SetValueSerializedString(Key, AssetScriptingUtils::ConvertToInternalPathsInText(Value)) != EPropertyBagResult::Success)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Value"), FString::Printf(TEXT("'%s' is not a valid %s value."), *Value, *Property->GetCPPType()));
		return;
	}
	if (!ValidateBagReferences(Asset, PreviewValues, Key, TEXT("Value")))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("SetPreviewVariable", "Set Dataflow Preview Variable"));
	Asset->Modify();
	Instance->GetPreviewBlueprintVariableOverrides() = MoveTemp(PreviewValues);
	Asset->MarkPackageDirty();
}

void UDataflowScriptingSubsystem::ClearPreviewVariable(UObject* Asset, const FString& VariableName)
{
	using namespace UE::DataflowScripting::Private;

	FDataflowInstance* Instance = ResolveInstance(Asset, /* bForWrite */ true);
	const UBlueprint* Blueprint = nullptr;
	const FBPVariableDescription* Variable = Instance ? ResolvePreviewVariable(*Instance, VariableName, Blueprint) : nullptr;
	if (!Variable)
	{
		return;
	}
	const FName Key(Variable->VarGuid.ToString());
	if (!Instance->GetPreviewBlueprintVariableOverrides().FindPropertyDescByName(Key))
	{
		RaiseError(ErrorCode::NotFound, TEXT("VariableName"), FString::Printf(TEXT("The asset does not set preview variable '%s'."), *VariableName));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("ClearPreviewVariable", "Clear Dataflow Preview Variable"));
	Asset->Modify();
	Instance->GetPreviewBlueprintVariableOverrides().RemovePropertyByName(Key);
	Asset->MarkPackageDirty();
}

UDataflow* UDataflowScriptingSubsystem::GetDataflowFromAsset(UObject* Asset)
{
	using namespace UE::DataflowScripting::Private;

	if (!Asset)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("Asset"), TEXT("Asset is null."));
		return nullptr;
	}
	if (!ValidateAsset(Asset, TEXT("Asset"), /* bForWrite */ false))
	{
		return nullptr;
	}
	UDataflow* Dataflow = UE::Dataflow::InstanceUtils::GetDataflowAssetFromObject(Asset);
	if (!Dataflow)
	{
		RaiseError(ErrorCode::NotFound, TEXT("Asset"), FString::Printf(TEXT("'%s' has no Dataflow graph."), *AssetScriptingUtils::ConvertToVirtualPath(*Asset)));
	}
	return Dataflow;
}

FDataflowInfo UDataflowScriptingSubsystem::GetDataflowInfo(UDataflow* Dataflow)
{
	using namespace UE::DataflowScripting::Private;

	FDataflowInfo Info;
	if (!ValidateDataflow(Dataflow, /* bForWrite */ false))
	{
		return Info;
	}

	const UObject* Asset = AssetScriptingUtils::GetOwningAsset(Dataflow);
	Info.AssetPath = Asset ? AssetScriptingUtils::ConvertToVirtualPath(*Asset) : Dataflow->GetPathName();
	Info.bIsEmbedded = !Dataflow->IsAsset();

	auto AddGraph = [&Info](const UEdGraph& EdGraph, bool bIsForEach)
	{
		FDataflowGraphSummary& Summary = Info.Graphs.AddDefaulted_GetRef();
		Summary.Path = GetGraphPath(&EdGraph);
		Summary.bIsForEach = bIsForEach;
		Summary.NodeCount = Algo::CountIf(EdGraph.Nodes, [](const UEdGraphNode* EdNode) { return EdNode && IsListedNode(EdNode); });
	};
	AddGraph(*Dataflow, false);
	for (const TObjectPtr<UDataflowSubGraph>& SubGraph : Dataflow->GetSubGraphs())
	{
		if (SubGraph)
		{
			AddGraph(*SubGraph, SubGraph->IsForEachSubGraph());
		}
	}

	Info.PreviewBlueprintClass = Dataflow->PreviewBlueprintClass ? Dataflow->PreviewBlueprintClass->GetPathName() : FString();
	if (const UPropertyBag* Bag = Dataflow->Variables.GetPropertyBagStruct())
	{
		for (const FPropertyBagPropertyDesc& Desc : Bag->GetPropertyDescs())
		{
			FDataflowVariableInfo& Variable = Info.Variables.AddDefaulted_GetRef();
			Variable.Name = Desc.Name.ToString();
			Variable.DataType = GetDataTypeName(Desc);
			const TValueOrError<FString, EPropertyBagResult> Value = Dataflow->Variables.GetValueSerializedString(Desc.Name);
			if (Value.HasValue())
			{
				Variable.DefaultValue = AssetScriptingUtils::ConvertToVirtualPathsInText(Value.GetValue());
			}
		}
	}
	return Info;
}

TArray<FDataflowNodeTypeInfo> UDataflowScriptingSubsystem::ListNodeTypes(UDataflow* Dataflow, const FString& Filter)
{
	using namespace UE::DataflowScripting::Private;

	TArray<FDataflowNodeTypeInfo> NodeTypes;
	if (Dataflow && !ValidateDataflow(Dataflow, /* bForWrite */ false))
	{
		return NodeTypes;
	}

	auto AddNodeType = [&NodeTypes, &Filter](FDataflowNodeTypeInfo&& NodeType)
	{
		if (Filter.IsEmpty() || NodeType.NodeType.Contains(Filter) || NodeType.DisplayName.Contains(Filter) || NodeType.Category.Contains(Filter))
		{
			NodeTypes.Add(MoveTemp(NodeType));
		}
	};

	for (const UE::Dataflow::FFactoryParameters& Parameters : UE::Dataflow::FNodeFactory::GetInstance()->RegisteredParameters())
	{
		if (Parameters.IsValid() && !GetNodeTypePrefix(Parameters.TypeName))
		{
			FDataflowNodeTypeInfo NodeType;
			NodeType.NodeType = Parameters.TypeName.ToString();
			NodeType.DisplayName = Parameters.DisplayName.ToString();
			NodeType.Category = Parameters.Category.ToString();
			NodeType.ToolTip = Parameters.ToolTip;
			NodeType.bIsDeprecated = Parameters.IsDeprecated();
			NodeType.bIsExperimental = Parameters.IsExperimental();
			AddNodeType(MoveTemp(NodeType));
		}
	}

	if (Dataflow)
	{
		for (const TObjectPtr<UDataflowSubGraph>& SubGraph : Dataflow->GetSubGraphs())
		{
			if (SubGraph)
			{
				FDataflowNodeTypeInfo NodeType;
				NodeType.NodeType = SubGraphNodeTypePrefix + SubGraph->GetName();
				NodeType.DisplayName = SubGraph->GetName();
				NodeType.Category = TEXT("SubGraph");
				AddNodeType(MoveTemp(NodeType));
			}
		}
		if (const UPropertyBag* Bag = Dataflow->Variables.GetPropertyBagStruct())
		{
			for (const FPropertyBagPropertyDesc& Desc : Bag->GetPropertyDescs())
			{
				FDataflowNodeTypeInfo NodeType;
				NodeType.NodeType = VariableNodeTypePrefix + Desc.Name.ToString();
				NodeType.DisplayName = Desc.Name.ToString();
				NodeType.Category = TEXT("Variable");
				AddNodeType(MoveTemp(NodeType));
			}
		}
	}
	return NodeTypes;
}

FDataflowNodeTypeInfo UDataflowScriptingSubsystem::GetNodeTypeInfo(const FString& NodeType)
{
	using namespace UE::DataflowScripting::Private;

	FDataflowNodeTypeInfo Info;
	const UE::Dataflow::FFactoryParameters* Parameters = ResolveRegisteredNodeType(NodeType, TEXT("NodeType"));
	if (!Parameters)
	{
		return Info;
	}
	Info.NodeType = Parameters->TypeName.ToString();
	Info.DisplayName = Parameters->DisplayName.ToString();
	Info.Category = Parameters->Category.ToString();
	Info.ToolTip = Parameters->ToolTip;
	Info.bIsDeprecated = Parameters->IsDeprecated();
	Info.bIsExperimental = Parameters->IsExperimental();

	if (const FDataflowNode* DefaultNode = Parameters->DefaultNodeObject.Get())
	{
		Info.bCanAddPins = DefaultNode->CanAddPin();
		for (const UE::Dataflow::FPin& Pin : DefaultNode->GetPins())
		{
			if (Pin.Direction == UE::Dataflow::FPin::EDirection::INPUT || Pin.Direction == UE::Dataflow::FPin::EDirection::OUTPUT)
			{
				FDataflowPinInfo& PinInfo = Info.Pins.AddDefaulted_GetRef();
				PinInfo.Name = Pin.Name.ToString();
				PinInfo.Direction = Pin.Direction == UE::Dataflow::FPin::EDirection::INPUT ? TEXT("Input") : TEXT("Output");
				PinInfo.DataType = Pin.Type.ToString();
			}
		}
		for (const FProperty* Property : GetEditableProperties(DefaultNode->TypedScriptStruct()))
		{
			FDataflowPropertyInfo& PropertyInfo = Info.Properties.AddDefaulted_GetRef();
			PropertyInfo.Name = Property->GetName();
			PropertyInfo.Type = Property->GetCPPType();
			PropertyInfo.Value = ExportPropertyValue(Property, DefaultNode);
			PropertyInfo.bIsReadOnly = Property->HasAnyPropertyFlags(CPF_EditConst);
		}
	}
	return Info;
}

FDataflowGraphInfo UDataflowScriptingSubsystem::GetGraphInfo(UDataflow* Dataflow, const FString& GraphPath)
{
	using namespace UE::DataflowScripting::Private;

	FDataflowGraphInfo Info;
	if (!ValidateDataflow(Dataflow, /* bForWrite */ false))
	{
		return Info;
	}
	const UEdGraph* EdGraph = ResolveGraph(Dataflow, GraphPath);
	if (!EdGraph)
	{
		return Info;
	}

	Info.Path = GetGraphPath(EdGraph);
	const UDataflowSubGraph* SubGraph = Cast<UDataflowSubGraph>(EdGraph);
	Info.bIsForEach = SubGraph && SubGraph->IsForEachSubGraph();
	for (const UEdGraphNode* EdNode : EdGraph->Nodes)
	{
		if (!EdNode || !IsListedNode(EdNode))
		{
			continue;
		}
		Info.Nodes.Add(MakeNodeInfo(Dataflow, EdNode));
		for (const UEdGraphPin* Pin : EdNode->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Output)
			{
				for (const UEdGraphPin* LinkedPin : Pin->LinkedTo)
				{
					if (LinkedPin && LinkedPin->GetOwningNodeUnchecked())
					{
						Info.Links.Add({ GetPinPath(Pin), GetPinPath(LinkedPin) });
					}
				}
			}
		}
	}
	return Info;
}

FString UDataflowScriptingSubsystem::AddGraph(UDataflow* Dataflow, const FString& GraphName, bool bIsForEach)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return FString();
	}
	if (GraphName.IsEmpty() || GraphName.Contains(TEXT("/")) || GraphName.Contains(TEXT(".")))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("GraphName"), FString::Printf(TEXT("Invalid graph name '%s': it must not be empty, nor contain \"/\" or \".\"."), *GraphName));
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("AddGraph", "Add Dataflow Sub-Graph"));
	const FName SubGraphName = UE::Dataflow::FEditAssetUtils::AddNewSubGraph(Dataflow, FName(*GraphName));
	UDataflowSubGraph* SubGraph = Dataflow->FindSubGraphByName(SubGraphName);
	if (!SubGraph)
	{
		Transaction.Cancel();
		RaiseError(ErrorCode::OperationFailed, TEXT("GraphName"), FString::Printf(TEXT("Failed to add sub-graph '%s'."), *GraphName));
		return FString();
	}
	if (bIsForEach)
	{
		SubGraph->Modify();
		SubGraph->SetForEachSubGraph(true);
	}
	return SubGraph->GetName();
}

FString UDataflowScriptingSubsystem::RenameGraph(UDataflow* Dataflow, const FString& GraphPath, const FString& NewName)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return FString();
	}
	UDataflowSubGraph* SubGraph = ResolveSubGraph(Dataflow, GraphPath);
	if (!SubGraph)
	{
		return FString();
	}
	if (NewName.IsEmpty() || NewName.Contains(TEXT("/")) || NewName.Contains(TEXT(".")) || !UE::Dataflow::FEditAssetUtils::IsUniqueDataflowSubObjectName(Dataflow, FName(*NewName)))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NewName"), FString::Printf(TEXT("'%s' is not a valid name, or is taken by another graph or node."), *NewName));
		return FString();
	}

	UE::Dataflow::FEditAssetUtils::RenameSubGraph(Dataflow, SubGraph->GetFName(), FName(*NewName));
	if (SubGraph->GetName() != NewName)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("NewName"), FString::Printf(TEXT("Failed to rename sub-graph '%s'."), *GraphPath));
		return FString();
	}
	return SubGraph->GetName();
}

void UDataflowScriptingSubsystem::RemoveGraph(UDataflow* Dataflow, const FString& GraphPath)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return;
	}
	if (UDataflowSubGraph* SubGraph = ResolveSubGraph(Dataflow, GraphPath))
	{
		UE::Dataflow::FEditAssetUtils::DeleteSubGraph(Dataflow, SubGraph->GetSubGraphGuid());
	}
}

void UDataflowScriptingSubsystem::SetGraphForEach(UDataflow* Dataflow, const FString& GraphPath, bool bIsForEach)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return;
	}
	if (UDataflowSubGraph* SubGraph = ResolveSubGraph(Dataflow, GraphPath))
	{
		FScopedTransaction Transaction(LOCTEXT("SetGraphForEach", "Set Dataflow Sub-Graph For Each"));
		SubGraph->Modify();
		SubGraph->SetForEachSubGraph(bIsForEach);
	}
}

FString UDataflowScriptingSubsystem::AddGraphBinding(UDataflow* Dataflow, const FString& GraphPath, const FString& Direction, const FString& BindingName, const FString& DataType)
{
	using namespace UE::DataflowScripting::Private;

	bool bIsInput = false;
	if (!ValidateDataflow(Dataflow, /* bForWrite */ true) || !ParseDirection(Direction, bIsInput))
	{
		return FString();
	}
	UDataflowSubGraph* SubGraph = ResolveSubGraph(Dataflow, GraphPath);
	if (!SubGraph)
	{
		return FString();
	}
	if (BindingName.IsEmpty())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("BindingName"), TEXT("BindingName is empty."));
		return FString();
	}

	UDataflowEdNode* TerminalEdNode = bIsInput ? FindSubGraphInputNode(SubGraph) : FindSubGraphOutputNode(SubGraph);
	if (!TerminalEdNode)
	{
		RaiseError(ErrorCode::NotFound, TEXT("GraphPath"), FString::Printf(TEXT("Sub-graph '%s' has no %s node. Add one with AddNode first."),
			*GraphPath, bIsInput ? TEXT("FDataflowSubGraphInputNode") : TEXT("FDataflowSubGraphOutputNode")));
		return FString();
	}
	const TSharedPtr<FDataflowNode> TerminalNode = TerminalEdNode->GetDataflowNode();
	const FStructProperty* BagProperty = nullptr;
	FInstancedPropertyBag* Bag = GetBindingPropertyBag(*TerminalNode, BagProperty);
	if (!Bag)
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("GraphPath"), TEXT("The sub-graph terminal node layout is not the expected one."));
		return FString();
	}

	const FName UniqueName = UE::Dataflow::Type::MakeUniqueNameForPropertyBag(FName(*BindingName), *Bag);
	FPropertyBagPropertyDesc Desc;
	if (!MakePropertyDesc(UniqueName.ToString(), DataType, Desc))
	{
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("AddGraphBinding", "Add Dataflow Sub-Graph Binding"));
	Dataflow->Modify();
	TerminalEdNode->Modify();
	Bag->AddProperties({ Desc });
	NotifyPropertiesChanged(Dataflow, TerminalEdNode, { BagProperty });
	// The nodes running the sub-graph update their pins from it
	SubGraph->NotifyGraphChanged();
	return GetNodePath(TerminalEdNode) + TEXT(".") + UniqueName.ToString();
}

void UDataflowScriptingSubsystem::RemoveGraphBinding(UDataflow* Dataflow, const FString& GraphPath, const FString& BindingName)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return;
	}
	UDataflowSubGraph* SubGraph = ResolveSubGraph(Dataflow, GraphPath);
	if (!SubGraph)
	{
		return;
	}

	FGraphBinding Binding;
	if (!ResolveGraphBinding(SubGraph, GraphPath, BindingName, Binding))
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveGraphBinding", "Remove Dataflow Sub-Graph Binding"));
	Dataflow->Modify();
	Binding.TerminalEdNode->Modify();
	if (UEdGraphPin* Pin = Binding.TerminalEdNode->FindPin(FName(*BindingName)))
	{
		EnsureSchema(SubGraph)->BreakPinLinks(*Pin, /* bSendsNodeNotifcation */ true);
	}
	Binding.Bag->RemovePropertyByName(FName(*BindingName));
	NotifyPropertiesChanged(Dataflow, Binding.TerminalEdNode, { Binding.BagProperty });
	SubGraph->NotifyGraphChanged();
}

FString UDataflowScriptingSubsystem::RenameGraphBinding(UDataflow* Dataflow, const FString& GraphPath, const FString& BindingName, const FString& NewName)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return FString();
	}
	UDataflowSubGraph* SubGraph = ResolveSubGraph(Dataflow, GraphPath);
	FGraphBinding Binding;
	if (!SubGraph || !ResolveGraphBinding(SubGraph, GraphPath, BindingName, Binding))
	{
		return FString();
	}
	if (NewName == BindingName)
	{
		return GetNodePath(Binding.TerminalEdNode) + TEXT(".") + NewName;
	}
	const FName NewBindingName(*NewName);
	if (NewName.IsEmpty() || FInstancedPropertyBag::SanitizePropertyName(NewBindingName) != NewBindingName || Binding.Bag->FindPropertyDescByName(NewBindingName))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NewName"), FString::Printf(TEXT("'%s' is not a valid binding name, or is taken by another binding of node '%s'."),
			*NewName, *GetNodePath(Binding.TerminalEdNode)));
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("RenameGraphBinding", "Rename Dataflow Sub-Graph Binding"));
	Dataflow->Modify();
	Binding.TerminalEdNode->Modify();
	if (Binding.Bag->RenameProperty(FName(*BindingName), NewBindingName) != EPropertyBagAlterationResult::Success)
	{
		Transaction.Cancel();
		RaiseError(ErrorCode::OperationFailed, TEXT("NewName"), FString::Printf(TEXT("Failed to rename binding '%s'."), *BindingName));
		return FString();
	}
	NotifyPropertiesChanged(Dataflow, Binding.TerminalEdNode, { Binding.BagProperty });
	SubGraph->NotifyGraphChanged();
	return GetNodePath(Binding.TerminalEdNode) + TEXT(".") + NewName;
}

void UDataflowScriptingSubsystem::SetGraphBindingDataType(UDataflow* Dataflow, const FString& GraphPath, const FString& BindingName, const FString& DataType)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return;
	}
	UDataflowSubGraph* SubGraph = ResolveSubGraph(Dataflow, GraphPath);
	FGraphBinding Binding;
	FPropertyBagPropertyDesc TypeDesc;
	if (!SubGraph || !ResolveGraphBinding(SubGraph, GraphPath, BindingName, Binding) || !MakePropertyDesc(BindingName, DataType, TypeDesc))
	{
		return;
	}

	// The binding keeps its ID, by which the pins of the input or output node and of the nodes running the sub-graph keep their links
	TArray<FPropertyBagPropertyDesc> Descs(Binding.Bag->GetPropertyBagStruct()->GetPropertyDescs());
	for (FPropertyBagPropertyDesc& Desc : Descs)
	{
		if (Desc.Name == TypeDesc.Name)
		{
			UE::StructUtils::SetPropertyDescFromPin(Desc, UE::StructUtils::GetPropertyDescAsPin(TypeDesc));
		}
	}

	FScopedTransaction Transaction(LOCTEXT("SetGraphBindingDataType", "Set Dataflow Sub-Graph Binding Type"));
	Dataflow->Modify();
	Binding.TerminalEdNode->Modify();
	Binding.Bag->MigrateToNewBagStruct(UPropertyBag::GetOrCreateFromDescs(Descs));
	NotifyPropertiesChanged(Dataflow, Binding.TerminalEdNode, { Binding.BagProperty });
	SubGraph->NotifyGraphChanged();
}

FDataflowNodeInfo UDataflowScriptingSubsystem::GetNodeInfo(UDataflow* Dataflow, const FString& NodePath)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ false))
	{
		return FDataflowNodeInfo();
	}
	const UEdGraphNode* EdNode = ResolveNode(Dataflow, NodePath);
	return EdNode ? MakeNodeInfo(Dataflow, EdNode) : FDataflowNodeInfo();
}

FDataflowNodeInfo UDataflowScriptingSubsystem::AddNode(UDataflow* Dataflow, const FString& GraphPath, const FString& NodeType, const FString& NodeName, FVector2D Position)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return FDataflowNodeInfo();
	}
	UEdGraph* EdGraph = ResolveGraph(Dataflow, GraphPath);
	if (!EdGraph)
	{
		return FDataflowNodeInfo();
	}

	FName TypeName;
	FName DefaultName;
	const UDataflowSubGraph* CalledSubGraph = nullptr;
	FName VariableName;
	if (NodeType.StartsWith(SubGraphNodeTypePrefix))
	{
		const FString SubGraphName = NodeType.RightChop(FCString::Strlen(SubGraphNodeTypePrefix));
		CalledSubGraph = ResolveSubGraph(Dataflow, SubGraphName, TEXT("NodeType"));
		if (!CalledSubGraph)
		{
			return FDataflowNodeInfo();
		}
		TypeName = FDataflowCallSubGraphNode::StaticType();
		DefaultName = CalledSubGraph->GetFName();
	}
	else if (NodeType.StartsWith(VariableNodeTypePrefix))
	{
		const FString Variable = NodeType.RightChop(FCString::Strlen(VariableNodeTypePrefix));
		if (!ResolveVariable(Dataflow, Variable))
		{
			return FDataflowNodeInfo();
		}
		TypeName = FGetDataflowVariableNode::StaticType();
		VariableName = FName(*Variable);
		DefaultName = VariableName;
	}
	else
	{
		const UE::Dataflow::FFactoryParameters* Parameters = ResolveRegisteredNodeType(NodeType, TEXT("NodeType"));
		if (!Parameters)
		{
			return FDataflowNodeInfo();
		}
		if (const TCHAR* Prefix = GetNodeTypePrefix(Parameters->TypeName))
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("NodeType"), FString::Printf(TEXT("'%s' nodes are added as '%s<Name>'. See ListNodeTypes."), *NodeType, Prefix));
			return FDataflowNodeInfo();
		}
		TypeName = Parameters->TypeName;
		DefaultName = Parameters->DisplayName;
	}

	FScopedTransaction Transaction(LOCTEXT("AddNode", "Add Dataflow Node"));
	UDataflowEdNode* EdNode = UE::Dataflow::FEditAssetUtils::AddNewNode(EdGraph, Position, NodeName.IsEmpty() ? DefaultName : FName(*NodeName), TypeName, /* FromPin */ nullptr);
	const TSharedPtr<FDataflowNode> DataflowNode = EdNode ? EdNode->GetDataflowNode() : nullptr;
	if (!EdNode || !DataflowNode)
	{
		Transaction.Cancel();
		RaiseError(ErrorCode::OperationFailed, TEXT("NodeType"), FString::Printf(TEXT("Failed to add a '%s' node."), *NodeType));
		return FDataflowNodeInfo();
	}

	if (CalledSubGraph)
	{
		if (FDataflowCallSubGraphNode* CallNode = DataflowNode->AsType<FDataflowCallSubGraphNode>())
		{
			// As FEdGraphSchemaAction_DataflowSubGraph::PerformAction
			CallNode->SetSubGraphGuid(CalledSubGraph->GetSubGraphGuid());
			EdNode->UpdatePinsFromDataflowNode();
			EdGraph->NotifyNodeChanged(EdNode);
		}
	}
	else if (!VariableName.IsNone())
	{
		if (FGetDataflowVariableNode* VariableNode = DataflowNode->AsType<FGetDataflowVariableNode>())
		{
			VariableNode->SetVariable(Dataflow, VariableName);
			Dataflow->RefreshEdNode(EdNode);
		}
	}
	return MakeNodeInfo(Dataflow, EdNode);
}

FDataflowNodeInfo UDataflowScriptingSubsystem::SetNodeProperties(UDataflow* Dataflow, const FString& NodePath, const TMap<FString, FString>& Properties)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return FDataflowNodeInfo();
	}
	UDataflowEdNode* EdNode = ResolveDataflowNode(Dataflow, NodePath);
	const TSharedPtr<FDataflowNode> DataflowNode = EdNode ? EdNode->GetDataflowNode() : nullptr;
	if (!EdNode || !DataflowNode)
	{
		return FDataflowNodeInfo();
	}

	// Every value is imported and checked before any is set
	const TArray<const FProperty*> EditableProperties = GetEditableProperties(DataflowNode->TypedScriptStruct());
	TArray<TPair<const FProperty*, FDefaultConstructedPropertyElement>> Values;
	for (const TPair<FString, FString>& Pair : Properties)
	{
		const FProperty* const* Property = EditableProperties.FindByPredicate([&Pair](const FProperty* Candidate) { return Candidate->GetName() == Pair.Key; });
		if (!Property)
		{
			TArray<FString> Names;
			for (const FProperty* Candidate : EditableProperties)
			{
				Names.Add(Candidate->GetName());
			}
			RaiseError(ErrorCode::NotFound, *Pair.Key, FString::Printf(TEXT("Node '%s' has no editable property '%s'. Properties: %s."), *NodePath, *Pair.Key, *JoinNames(Names)));
			return FDataflowNodeInfo();
		}
		if ((*Property)->HasAnyPropertyFlags(CPF_EditConst))
		{
			RaiseError(ErrorCode::ReadOnly, *Pair.Key, FString::Printf(TEXT("Property '%s' of node '%s' is read-only."), *Pair.Key, *NodePath));
			return FDataflowNodeInfo();
		}
		void* Value = Values.Emplace_GetRef(*Property, FDefaultConstructedPropertyElement(*Property)).Value.GetObjAddress();
		if (!ImportPropertyText(*Property, Value, Pair.Value))
		{
			RaiseError(ErrorCode::InvalidArgument, *Pair.Key, FString::Printf(TEXT("'%s' is not a valid %s value."), *Pair.Value, *(*Property)->GetCPPType()));
			return FDataflowNodeInfo();
		}
		if (!ValidateValueReferences(Dataflow, *Property, Value, Pair.Key))
		{
			return FDataflowNodeInfo();
		}
	}

	FScopedTransaction Transaction(LOCTEXT("SetNodeProperties", "Set Dataflow Node Properties"));
	Dataflow->Modify();  // Owns the Dataflow node values
	EdNode->Modify();
	for (const TPair<const FProperty*, FDefaultConstructedPropertyElement>& Value : Values)
	{
		const FProperty* Property = Value.Key;
		void* NodeValue = Property->ContainerPtrToValuePtr<void>(DataflowNode.Get());
		const FObjectPropertyBase* ObjectProperty = CastField<FObjectPropertyBase>(Property);
		const bool bIsInstanced = ObjectProperty && Property->HasAnyPropertyFlags(CPF_InstancedReference | CPF_PersistentInstance);
		UObject* ReplacedObject = bIsInstanced ? ObjectProperty->GetObjectPropertyValue(NodeValue) : nullptr;
		Property->CopyCompleteValue(NodeValue, Value.Value.GetObjAddress());

		// The node owns its instanced objects: one read from another graph is duplicated rather than shared, which could not be saved
		UObject* InstancedObject = bIsInstanced ? ObjectProperty->GetObjectPropertyValue(NodeValue) : nullptr;
		if (InstancedObject && InstancedObject->GetPackage() != Dataflow->GetPackage())
		{
			// The duplicate takes the name of the object it copies, which is often that of the object it replaces (the node's default):
			// that one, owned by no node anymore, leaves the graph
			const FName DesiredName = InstancedObject->GetFName();
			UObject* NameOwner = StaticFindObjectFast(nullptr, Dataflow, DesiredName);
			if (NameOwner && NameOwner == ReplacedObject)
			{
				ReplacedObject->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors);
				NameOwner = nullptr;
			}
			ObjectProperty->SetObjectPropertyValue(NodeValue, DuplicateObject(InstancedObject, Dataflow, NameOwner ? NAME_None : DesiredName));
		}
		// One at a time, as the details panel does: a node can update other properties from a change (e.g. a variable node from its variable)
		NotifyPropertiesChanged(Dataflow, EdNode, { Property });
	}
	Dataflow->MarkPackageDirty();
	return MakeNodeInfo(Dataflow, EdNode);
}

FDataflowNodeInfo UDataflowScriptingSubsystem::AddNodePins(UDataflow* Dataflow, const FString& NodePath, int32 Count)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return FDataflowNodeInfo();
	}
	UDataflowEdNode* EdNode = ResolveDataflowNode(Dataflow, NodePath);
	const TSharedPtr<FDataflowNode> DataflowNode = EdNode ? EdNode->GetDataflowNode() : nullptr;
	if (!EdNode || !DataflowNode)
	{
		return FDataflowNodeInfo();
	}
	if (Count < 1 || !DataflowNode->CanAddPin())
	{
		RaiseError(ErrorCode::InvalidArgument, Count < 1 ? TEXT("Count") : TEXT("NodePath"), Count < 1
			? FString::Printf(TEXT("Count must be at least 1, not %d."), Count)
			: FString::Printf(TEXT("Node '%s' cannot have pins added."), *NodePath));
		return FDataflowNodeInfo();
	}

	FScopedTransaction Transaction(LOCTEXT("AddNodePins", "Add Dataflow Node Pins"));
	Dataflow->Modify();
	EdNode->Modify();
	for (int32 Index = 0; Index < Count && DataflowNode->CanAddPin(); ++Index)
	{
		EdNode->AddOptionPin();
	}
	return MakeNodeInfo(Dataflow, EdNode);
}

FDataflowNodeInfo UDataflowScriptingSubsystem::RemoveNodePins(UDataflow* Dataflow, const FString& NodePath, int32 Count)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return FDataflowNodeInfo();
	}
	UDataflowEdNode* EdNode = ResolveDataflowNode(Dataflow, NodePath);
	const TSharedPtr<FDataflowNode> DataflowNode = EdNode ? EdNode->GetDataflowNode() : nullptr;
	if (!EdNode || !DataflowNode)
	{
		return FDataflowNodeInfo();
	}
	if (Count < 1 || !DataflowNode->CanRemovePin())
	{
		RaiseError(ErrorCode::InvalidArgument, Count < 1 ? TEXT("Count") : TEXT("NodePath"), Count < 1
			? FString::Printf(TEXT("Count must be at least 1, not %d."), Count)
			: FString::Printf(TEXT("Node '%s' has no pin that can be removed."), *NodePath));
		return FDataflowNodeInfo();
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveNodePins", "Remove Dataflow Node Pins"));
	Dataflow->Modify();
	EdNode->Modify();
	for (int32 Index = 0; Index < Count && DataflowNode->CanRemovePin(); ++Index)
	{
		EdNode->RemoveOptionPin();
	}
	return MakeNodeInfo(Dataflow, EdNode);
}

FDataflowNodeInfo UDataflowScriptingSubsystem::SetPinType(UDataflow* Dataflow, const FString& PinPath, const FString& DataType)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return FDataflowNodeInfo();
	}
	UEdGraphPin* Pin = ResolvePin(Dataflow, PinPath, TEXT("PinPath"), EGPD_Output);
	UDataflowEdNode* EdNode = Pin ? Cast<UDataflowEdNode>(Pin->GetOwningNode()) : nullptr;
	FDataflowConnection* Connection = EdNode ? UDataflowEdNode::GetConnectionFromPin(Pin) : nullptr;
	FDataflowNode* DataflowNode = Connection ? Connection->GetOwningNode() : nullptr;
	if (!DataflowNode)
	{
		if (Pin)
		{
			RaiseError(ErrorCode::InvalidArgument, TEXT("PinPath"), FString::Printf(TEXT("Pin '%s' is not a Dataflow node pin."), *PinPath));
		}
		return FDataflowNodeInfo();
	}
	if (Connection->GetType() == FName(*DataType))
	{
		return MakeNodeInfo(Dataflow, EdNode);
	}
	// The same conditions as the "Convert to" menu of the graph editor
	if (!Connection->IsAnyType() || Connection->IsTypeLocked())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("PinPath"), FString::Printf(TEXT("The type of pin '%s' cannot be changed."), *PinPath));
		return FDataflowNodeInfo();
	}
	if (Connection->IsConnected() || Connection->IsAnytypeDependencyConnected())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("PinPath"), FString::Printf(TEXT("Pin '%s', or a pin whose type depends on it, is linked: remove the link first."), *PinPath));
		return FDataflowNodeInfo();
	}
	TArray<FName> SupportedTypes;
	Connection->GetSupportedTypes(SupportedTypes);
	if (!SupportedTypes.Contains(FName(*DataType)))
	{
		TArray<FString> SupportedTypeNames;
		Algo::Transform(SupportedTypes, SupportedTypeNames, [](FName Type) { return Type.ToString(); });
		RaiseError(ErrorCode::InvalidArgument, TEXT("DataType"), FString::Printf(TEXT("Pin '%s' cannot take type '%s'. Supported types: %s."),
			*PinPath, *DataType, *JoinNames(SupportedTypeNames)));
		return FDataflowNodeInfo();
	}

	FScopedTransaction Transaction(LOCTEXT("SetPinType", "Set Dataflow Pin Type"));
	Dataflow->Modify();
	EdNode->Modify();
	DataflowNode->SetOutputConnectionConcreteType(Connection, FName(*DataType));
	DataflowNode->NotifyConnectionTypeChanged(Connection);
	EdNode->UpdatePinsFromDataflowNode();
	DataflowNode->Invalidate();
	return MakeNodeInfo(Dataflow, EdNode);
}

void UDataflowScriptingSubsystem::ExecuteNodeFunction(UDataflow* Dataflow, const FString& NodePath, const FString& FunctionName)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return;
	}
	UDataflowEdNode* EdNode = ResolveDataflowNode(Dataflow, NodePath);
	const TSharedPtr<FDataflowNode> DataflowNode = EdNode ? EdNode->GetDataflowNode() : nullptr;
	if (!EdNode || !DataflowNode)
	{
		return;
	}

	TArray<FString> FunctionNames;
	const FStructProperty* FunctionProperty = FindFunctionProperty(*DataflowNode, FunctionName, FunctionNames);
	if (!FunctionProperty)
	{
		RaiseError(ErrorCode::NotFound, TEXT("FunctionName"), FString::Printf(TEXT("Node '%s' has no function '%s'. Functions: %s."), *NodePath, *FunctionName, *JoinNames(FunctionNames)));
		return;
	}
	// The details panel disables the button when it is read only or its edit condition fails
	if (FunctionProperty->HasAnyPropertyFlags(CPF_EditConst) ||
		!EditConditionEvaluator::IsPropertyEditable(FunctionProperty, DataflowNode->TypedScriptStruct(), DataflowNode.Get()))
	{
		RaiseError(ErrorCode::ReadOnly, TEXT("FunctionName"), FString::Printf(TEXT("Function '%s' of node '%s' is disabled."), *FunctionName, *NodePath));
		return;
	}

	TSharedPtr<UE::Dataflow::FEngineContext> Context = MakeEngineContext(Dataflow);
	// A fresh context has no other listener: collect its errors to raise them
	TArray<FString> Errors;
	const FDelegateHandle OnContextLogHandle = Context->GetOnContextLogMulticast().AddLambda(
		[&Errors](const UE::Dataflow::FContext::FLogMessage& Message)
		{
			if (Message.Severity == EMessageSeverity::Error)
			{
				Errors.Add(Message.Text.ToString());
			}
		});

	UE::Dataflow::FTimestamp LastNodeTimestamp = UE::Dataflow::FTimestamp::Invalid;
	FDataflowEditorCommands::ExecuteFunctionProperty(*EdNode, *FunctionProperty, *Context,
		[Dataflow, EdNode, FunctionProperty, &Context, &LastNodeTimestamp]()
		{
			FDataflowEditorCommands::OnPropertyValueChanged(Dataflow, Context, LastNodeTimestamp,
				FPropertyChangedEvent(const_cast<FStructProperty*>(FunctionProperty), EPropertyChangeType::ValueSet), TSet<TObjectPtr<UDataflowEdNode>>{ EdNode });
		});
	Context->GetOnContextLogMulticast().Remove(OnContextLogHandle);

	Dataflow->RefreshEdNode(EdNode);
	Dataflow->MarkPackageDirty();
	if (!Errors.IsEmpty())
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("FunctionName"), FString::Join(Errors, TEXT("\n")));
	}
}

FDataflowNodeInfo UDataflowScriptingSubsystem::AddComment(UDataflow* Dataflow, const FString& GraphPath, const FString& Comment, FVector2D Position, FVector2D Size, FLinearColor Color)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return FDataflowNodeInfo();
	}
	UEdGraph* EdGraph = ResolveGraph(Dataflow, GraphPath);
	if (!EdGraph)
	{
		return FDataflowNodeInfo();
	}

	FScopedTransaction Transaction(LOCTEXT("AddComment", "Add Dataflow Comment"));
	UEdGraphNode_Comment* CommentNode = Cast<UEdGraphNode_Comment>(UE::Dataflow::FEditAssetUtils::AddNewComment(EdGraph, Position, Size));
	if (!CommentNode)
	{
		Transaction.Cancel();
		RaiseError(ErrorCode::OperationFailed, TEXT("GraphPath"), TEXT("Failed to add a comment."));
		return FDataflowNodeInfo();
	}
	CommentNode->Modify();
	CommentNode->NodeComment = Comment;
	CommentNode->CommentColor = Color;
	// AddNewComment snaps to the grid
	CommentNode->NodePosX = FMath::RoundToInt32(Position.X);
	CommentNode->NodePosY = FMath::RoundToInt32(Position.Y);
	CommentNode->NodeWidth = FMath::RoundToInt32(Size.X);
	CommentNode->NodeHeight = FMath::RoundToInt32(Size.Y);
	return MakeNodeInfo(Dataflow, CommentNode);
}

void UDataflowScriptingSubsystem::SetComment(UDataflow* Dataflow, const FString& NodePath, const FString& Comment)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return;
	}
	if (UEdGraphNode_Comment* CommentNode = ResolveComment(Dataflow, NodePath))
	{
		FScopedTransaction Transaction(LOCTEXT("SetComment", "Set Dataflow Comment"));
		CommentNode->Modify();
		CommentNode->NodeComment = Comment;
	}
}

void UDataflowScriptingSubsystem::SetCommentStyle(UDataflow* Dataflow, const FString& NodePath, FLinearColor Color, int32 FontSize, bool bShowBubble, bool bColorBubble, bool bMovesNodes)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return;
	}
	if (FontSize < 1 || FontSize > 1000)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("FontSize"), FString::Printf(TEXT("FontSize must be 1 to 1000, not %d."), FontSize));
		return;
	}
	if (UEdGraphNode_Comment* CommentNode = ResolveComment(Dataflow, NodePath))
	{
		FScopedTransaction Transaction(LOCTEXT("SetCommentStyle", "Set Dataflow Comment Style"));
		CommentNode->Modify();
		CommentNode->CommentColor = Color;
		CommentNode->FontSize = FontSize;
		CommentNode->bCommentBubbleVisible_InDetailsPanel = bShowBubble;
		CommentNode->bCommentBubbleVisible = bShowBubble;
		CommentNode->bColorCommentBubble = bColorBubble;
		CommentNode->MoveMode = bMovesNodes ? ECommentBoxMode::GroupMovement : ECommentBoxMode::NoGroupMovement;
	}
}

void UDataflowScriptingSubsystem::RemoveNodes(UDataflow* Dataflow, const TArray<FString>& NodePaths)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return;
	}
	TMap<UEdGraph*, TArray<UEdGraphNode*>> NodesByGraph;
	for (const FString& NodePath : NodePaths)
	{
		UEdGraphNode* EdNode = ResolveNode(Dataflow, NodePath, TEXT("NodePaths"));
		if (!EdNode)
		{
			return;
		}
		NodesByGraph.FindOrAdd(EdNode->GetGraph()).AddUnique(EdNode);
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveNodes", "Remove Dataflow Nodes"));
	for (const TPair<UEdGraph*, TArray<UEdGraphNode*>>& Pair : NodesByGraph)
	{
		UE::Dataflow::FEditAssetUtils::DeleteNodes(Pair.Key, Pair.Value);
	}
}

void UDataflowScriptingSubsystem::SetNodePosition(UDataflow* Dataflow, const FString& NodePath, FVector2D Position)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return;
	}
	if (UEdGraphNode* EdNode = ResolveNode(Dataflow, NodePath))
	{
		FScopedTransaction Transaction(LOCTEXT("SetNodePosition", "Move Dataflow Node"));
		EdNode->Modify();
		EdNode->NodePosX = FMath::RoundToInt32(Position.X);
		EdNode->NodePosY = FMath::RoundToInt32(Position.Y);
	}
}

FString UDataflowScriptingSubsystem::RenameNode(UDataflow* Dataflow, const FString& NodePath, const FString& NewName)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return FString();
	}
	UDataflowEdNode* EdNode = ResolveDataflowNode(Dataflow, NodePath);
	const TSharedPtr<FDataflowNode> DataflowNode = EdNode ? EdNode->GetDataflowNode() : nullptr;
	if (!EdNode || !DataflowNode)
	{
		return FString();
	}
	const FName NewNodeName(*NewName);
	if (NewNodeName == EdNode->GetFName())
	{
		return GetNodePath(EdNode);
	}
	if (NewName.IsEmpty() || !FName::IsValidXName(NewName, INVALID_OBJECTNAME_CHARACTERS))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NewName"), FString::Printf(TEXT("'%s' is not a valid node name."), *NewName));
		return FString();
	}
	// One Dataflow graph holds the nodes of the main graph and of the sub-graphs, by name
	bool bIsUnique = ::IsUniqueObjectName(NewNodeName, Dataflow) && !(Dataflow->GetDataflow() && Dataflow->GetDataflow()->FindBaseNode(NewNodeName));
	for (const TObjectPtr<UDataflowSubGraph>& SubGraph : Dataflow->GetSubGraphs())
	{
		bIsUnique = bIsUnique && ::IsUniqueObjectName(NewNodeName, SubGraph);
	}
	if (!bIsUnique)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NewName"), FString::Printf(TEXT("'%s' is taken by another node of the graph or of its sub-graphs."), *NewName));
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("RenameNode", "Rename Dataflow Node"));
	Dataflow->Modify();
	EdNode->Modify();
	EdNode->Rename(*NewName, nullptr, REN_DontCreateRedirectors);
	DataflowNode->SetName(NewNodeName);
	return GetNodePath(EdNode);
}

void UDataflowScriptingSubsystem::AddLink(UDataflow* Dataflow, const FString& OutputPinPath, const FString& InputPinPath)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return;
	}
	UEdGraphPin* OutputPin = ResolvePin(Dataflow, OutputPinPath, TEXT("OutputPinPath"), EGPD_Output);
	UEdGraphPin* InputPin = OutputPin ? ResolvePin(Dataflow, InputPinPath, TEXT("InputPinPath"), EGPD_Input) : nullptr;
	if (!OutputPin || !InputPin)
	{
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("AddLink", "Link Dataflow Pins"));
	if (!Link(OutputPin, InputPin, TEXT("InputPinPath")))
	{
		Transaction.Cancel();
	}
}

FString UDataflowScriptingSubsystem::AddLinkWithNewPin(UDataflow* Dataflow, const FString& SourcePinPath, const FString& TargetNodePath)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return FString();
	}
	UEdGraphPin* SourcePin = ResolvePin(Dataflow, SourcePinPath, TEXT("SourcePinPath"));
	UDataflowEdNode* TargetEdNode = SourcePin ? ResolveDataflowNode(Dataflow, TargetNodePath, TEXT("TargetNodePath")) : nullptr;
	if (!SourcePin || !TargetEdNode)
	{
		return FString();
	}
	UDataflowEdNode* SourceEdNode = CastChecked<UDataflowEdNode>(SourcePin->GetOwningNode());
	const TSharedPtr<FDataflowNode> SourceNode = SourceEdNode->GetDataflowNode();
	const TSharedPtr<FDataflowNode> TargetNode = TargetEdNode->GetDataflowNode();
	const FDataflowConnection* SourceConnection = SourceNode ? FindConnection(*SourceNode, SourcePin) : nullptr;
	if (!SourceConnection || !TargetNode || !TargetNode->SupportsDropConnectionOnNode(SourceConnection->GetType(), SourceConnection->GetDirection()))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("TargetNodePath"), FString::Printf(TEXT("Node '%s' cannot add a pin for '%s'."), *TargetNodePath, *SourcePinPath));
		return FString();
	}
	// Checked before adding the pin, which cancelling the transaction would not remove
	if (SourceEdNode->GetGraph() != TargetEdNode->GetGraph())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("TargetNodePath"), TEXT("The source pin and the target node must be in the same graph."));
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("AddLinkWithNewPin", "Link Dataflow Pin To New Pin"));
	Dataflow->Modify();
	TargetEdNode->Modify();
	const FDataflowConnection* NewConnection = TargetNode->OnDropConnectionOnNode(*SourceConnection);
	if (!NewConnection)
	{
		Transaction.Cancel();
		RaiseError(ErrorCode::OperationFailed, TEXT("TargetNodePath"), FString::Printf(TEXT("Node '%s' did not add a pin for '%s'."), *TargetNodePath, *SourcePinPath));
		return FString();
	}
	const FName NewPinName = NewConnection->GetName();
	TargetEdNode->UpdatePinsFromDataflowNode();
	Dataflow->RefreshEdNode(TargetEdNode);
	TargetEdNode->GetGraph()->NotifyGraphChanged();

	UEdGraphPin* NewPin = TargetEdNode->FindPin(NewPinName, SourcePin->Direction == EGPD_Output ? EGPD_Input : EGPD_Output);
	if (!NewPin)
	{
		Transaction.Cancel();
		RaiseError(ErrorCode::OperationFailed, TEXT("TargetNodePath"), FString::Printf(TEXT("Node '%s' has no pin '%s' after adding it."), *TargetNodePath, *NewPinName.ToString()));
		return FString();
	}
	const bool bIsLinked = SourcePin->Direction == EGPD_Output ? Link(SourcePin, NewPin, TEXT("SourcePinPath")) : Link(NewPin, SourcePin, TEXT("SourcePinPath"));
	if (!bIsLinked)
	{
		Transaction.Cancel();
		return FString();
	}
	return GetPinPath(NewPin);
}

void UDataflowScriptingSubsystem::RemoveLink(UDataflow* Dataflow, const FString& OutputPinPath, const FString& InputPinPath)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return;
	}
	UEdGraphPin* OutputPin = ResolvePin(Dataflow, OutputPinPath, TEXT("OutputPinPath"), EGPD_Output);
	UEdGraphPin* InputPin = OutputPin ? ResolvePin(Dataflow, InputPinPath, TEXT("InputPinPath"), EGPD_Input) : nullptr;
	if (!OutputPin || !InputPin)
	{
		return;
	}
	if (!OutputPin->LinkedTo.Contains(InputPin))
	{
		RaiseError(ErrorCode::NotFound, TEXT("InputPinPath"), FString::Printf(TEXT("'%s' is not linked to '%s'."), *OutputPinPath, *InputPinPath));
		return;
	}

	FScopedTransaction Transaction(LOCTEXT("RemoveLink", "Unlink Dataflow Pins"));
	EnsureSchema(OutputPin->GetOwningNode()->GetGraph())->BreakSinglePinLink(OutputPin, InputPin);
}

int32 UDataflowScriptingSubsystem::RemoveAllLinks(UDataflow* Dataflow, const FString& PinPath)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return 0;
	}
	UEdGraphPin* Pin = ResolvePin(Dataflow, PinPath, TEXT("PinPath"));
	if (!Pin || Pin->LinkedTo.IsEmpty())
	{
		return 0;
	}

	const int32 LinkCount = Pin->LinkedTo.Num();
	FScopedTransaction Transaction(LOCTEXT("RemoveAllLinks", "Unlink Dataflow Pin"));
	EnsureSchema(Pin->GetOwningNode()->GetGraph())->BreakPinLinks(*Pin, /* bSendsNodeNotifcation */ true);
	return LinkCount;
}

FString UDataflowScriptingSubsystem::AddVariable(UDataflow* Dataflow, const FString& VariableName, const FString& DataType, const FString& DefaultValue)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return FString();
	}
	if (VariableName.IsEmpty())
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("VariableName"), TEXT("VariableName is empty."));
		return FString();
	}
	FPropertyBagPropertyDesc Desc;
	if (!MakePropertyDesc(VariableName, DataType, Desc))
	{
		return FString();
	}
	FInstancedPropertyBag Value;
	if (!DefaultValue.IsEmpty() && (!MakeVariableValueBag(Desc, DefaultValue, Value) || !ValidateBagReferences(Dataflow, Value, Desc.Name, TEXT("DefaultValue"))))
	{
		return FString();
	}

	FScopedTransaction Transaction(LOCTEXT("AddVariable", "Add Dataflow Variable"));
	const FName UniqueName = UE::Dataflow::FEditAssetUtils::AddNewVariable(Dataflow, FName(*VariableName), Desc);
	if (!DefaultValue.IsEmpty())
	{
		if (UniqueName != Desc.Name)
		{
			Desc.Name = UniqueName;
			Value.Reset();
			MakeVariableValueBag(Desc, DefaultValue, Value);
		}
		UE::Dataflow::FEditAssetUtils::SetVariableValue(Dataflow, UniqueName, Value);
	}
	return UniqueName.ToString();
}

FString UDataflowScriptingSubsystem::RenameVariable(UDataflow* Dataflow, const FString& VariableName, const FString& NewName)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true) || !ResolveVariable(Dataflow, VariableName))
	{
		return FString();
	}
	const FName NewVariableName(*NewName);
	if (NewName.IsEmpty() || NewVariableName.IsNone() || Dataflow->Variables.FindPropertyDescByName(NewVariableName))
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NewName"), FString::Printf(TEXT("'%s' is empty, None, or taken by another variable."), *NewName));
		return FString();
	}
	// the members panel refuses any name SanitizePropertyName would change, so make sure scripting refuses it too
	if (FInstancedPropertyBag::SanitizePropertyName(NewVariableName) != NewVariableName)
	{
		RaiseError(ErrorCode::InvalidArgument, TEXT("NewName"), FString::Printf(TEXT("'%s' is not a valid variable name."), *NewName));
		return FString();
	}
	UE::Dataflow::FEditAssetUtils::RenameVariable(Dataflow, FName(*VariableName), NewVariableName);
	if (!Dataflow->Variables.FindPropertyDescByName(NewVariableName))
	{
		RaiseError(ErrorCode::OperationFailed, TEXT("NewName"), FString::Printf(TEXT("Failed to rename variable '%s'."), *VariableName));
		return FString();
	}
	return NewName;
}

void UDataflowScriptingSubsystem::SetVariableDataType(UDataflow* Dataflow, const FString& VariableName, const FString& DataType)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true) || !ResolveVariable(Dataflow, VariableName))
	{
		return;
	}
	FPropertyBagPropertyDesc Desc;
	if (MakePropertyDesc(VariableName, DataType, Desc))
	{
		UE::Dataflow::FEditAssetUtils::SetVariableType(Dataflow, FName(*VariableName), UE::StructUtils::GetPropertyDescAsPin(Desc));
	}
}

void UDataflowScriptingSubsystem::SetVariableDefaultValue(UDataflow* Dataflow, const FString& VariableName, const FString& DefaultValue)
{
	using namespace UE::DataflowScripting::Private;

	if (!ValidateDataflow(Dataflow, /* bForWrite */ true))
	{
		return;
	}
	const FPropertyBagPropertyDesc* Desc = ResolveVariable(Dataflow, VariableName);
	FInstancedPropertyBag Value;
	if (Desc && MakeVariableValueBag(*Desc, DefaultValue, Value) && ValidateBagReferences(Dataflow, Value, Desc->Name, TEXT("DefaultValue")))
	{
		UE::Dataflow::FEditAssetUtils::SetVariableValue(Dataflow, Desc->Name, Value);
	}
}

void UDataflowScriptingSubsystem::RemoveVariable(UDataflow* Dataflow, const FString& VariableName)
{
	using namespace UE::DataflowScripting::Private;

	if (ValidateDataflow(Dataflow, /* bForWrite */ true) && ResolveVariable(Dataflow, VariableName))
	{
		UE::Dataflow::FEditAssetUtils::DeleteVariable(Dataflow, FName(*VariableName));
	}
}

#undef LOCTEXT_NAMESPACE
