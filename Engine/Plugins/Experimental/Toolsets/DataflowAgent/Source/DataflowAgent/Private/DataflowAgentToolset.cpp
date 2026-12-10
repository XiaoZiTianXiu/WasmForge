// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DataflowAgentToolset.h"

#include "AssetToolsModule.h"
#include "Dataflow/DataflowEdNode.h"
#include "Dataflow/DataflowInputOutput.h"
#include "Dataflow/DataflowNode.h"
#include "Dataflow/DataflowObject.h"
#include "Dataflow/DataflowScriptingSubsystem.h"
#include "Dataflow/DataflowSubGraph.h"
#include "Dataflow/DataflowVariableNodes.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Editor.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraphNode_Comment.h"
#include "IAssetTools.h"
#include "JsonObjectConverter.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/PackageName.h"
#include "Policies/CondensedJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/Class.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectIterator.h"

// ---------------------------------------------------------------------------
// Internal helpers
// ---------------------------------------------------------------------------
namespace DataflowAgentToolset
{
	/** Serialize any JSON value array to a compact string */
	static FString JsonArrayToString(const TArray<TSharedPtr<FJsonValue>>& Array)
	{
		FString Out;
		TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Array, Writer);
		return Out;
	}

	/** Serialize a JSON object to a compact string */
	static FString JsonObjectToString(const TSharedPtr<FJsonObject>& Obj)
	{
		FString Out;
		TSharedRef<TJsonWriter<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>> Writer =
			TJsonWriterFactory<TCHAR, TCondensedJsonPrintPolicy<TCHAR>>::Create(&Out);
		FJsonSerializer::Serialize(Obj.ToSharedRef(), Writer);
		return Out;
	}

	/** Try to parse a JSON object from a string; returns null on failure */
	static TSharedPtr<FJsonObject> ParseJsonObject(const FString& JsonStr)
	{
		TSharedPtr<FJsonObject> Obj;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonStr);
		FJsonSerializer::Deserialize(Reader, Obj);
		return Obj;
	}

	/**
	 * Find a UScriptStruct from a Dataflow type name like "FAddFloatsDataflowNode".
	 * UScriptStructs are registered without the leading "F".
	 */
	static UScriptStruct* FindNodeStruct(FName TypeName)
	{
		FString StructName = TypeName.ToString();
		// Strip leading "F" (USTRUCT convention)
		if (StructName.Len() > 1 && StructName[0] == TEXT('F'))
		{
			StructName = StructName.RightChop(1);
		}
		for (TObjectIterator<UScriptStruct> It; It; ++It)
		{
			if ((*It)->GetName() == StructName)
			{
				return *It;
			}
		}
		return nullptr;
	}

	/**
	 * Find a UClass from a name like "StaticMesh", "UStaticMesh", or "AMyActor".
	 * UClasses are registered without the leading "U" or "A".
	 */
	static UClass* FindClass(FName ClassName)
	{
		FString Name = ClassName.ToString();
		// Strip leading "U" or "A" (UCLASS convention)
		if (Name.Len() > 1 && (Name[0] == TEXT('U') || Name[0] == TEXT('A')))
		{
			Name = Name.RightChop(1);
		}
		for (TObjectIterator<UClass> It; It; ++It)
		{
			if ((*It)->GetName() == Name)
			{
				return *It;
			}
		}
		return nullptr;
	}

	/** Get the owning UDataflow asset from an EdNode */
	static UDataflow* GetDataflowFromEdNode(const UDataflowEdNode* EdNode)
	{
		if (!EdNode) return nullptr;
		return UDataflow::GetDataflowAssetFromEdGraph(EdNode->GetGraph());
	}

	static UDataflowScriptingSubsystem* GetScripting()
	{
		UDataflowScriptingSubsystem* Scripting = GEditor ? GEditor->GetEditorSubsystem<UDataflowScriptingSubsystem>() : nullptr;
		if (!Scripting)
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("Error: The Dataflow scripting subsystem is not available"));
		}
		return Scripting;
	}

	/** The path of a graph in UDataflowScriptingSubsystem: empty for the main graph, the sub-graph name otherwise */
	static FString GetGraphPath(const UEdGraph* EdGraph)
	{
		const UDataflowSubGraph* SubGraph = Cast<UDataflowSubGraph>(EdGraph);
		return SubGraph ? SubGraph->GetName() : FString();
	}

	/** The path of a node in UDataflowScriptingSubsystem: "NodeName", or "SubGraphName/NodeName" in a sub-graph */
	static FString GetNodePath(const UEdGraphNode* EdNode)
	{
		FString Name = EdNode->GetName();
		if (const UDataflowEdNode* DataflowEdNode = Cast<UDataflowEdNode>(EdNode))
		{
			if (const TSharedPtr<const FDataflowNode> DataflowNode = DataflowEdNode->GetDataflowNode())
			{
				Name = DataflowNode->GetName().ToString();
			}
		}
		const FString GraphPath = GetGraphPath(EdNode->GetGraph());
		return GraphPath.IsEmpty() ? Name : GraphPath / Name;
	}

	/** The EdNode a UDataflowScriptingSubsystem node info describes */
	static UEdGraphNode* FindEdNode(UDataflow* Graph, const FDataflowNodeInfo& Info)
	{
		const UEdGraph* EdGraph = Info.GraphPath.IsEmpty() ? static_cast<UEdGraph*>(Graph) : Graph->FindSubGraphByName(FName(*Info.GraphPath));
		if (EdGraph)
		{
			for (UEdGraphNode* EdNode : EdGraph->Nodes)
			{
				if (EdNode && GetNodePath(EdNode) == Info.Path)
				{
					return EdNode;
				}
			}
		}
		return nullptr;
	}

	static TArray<TSharedPtr<FJsonValue>> GetPinsJson(const TArray<FDataflowPinInfo>& Pins, const TCHAR* Direction)
	{
		TArray<TSharedPtr<FJsonValue>> Result;
		for (const FDataflowPinInfo& Pin : Pins)
		{
			if (Pin.Direction == Direction)
			{
				TSharedPtr<FJsonObject> PinObj = MakeShared<FJsonObject>();
				PinObj->SetStringField(TEXT("name"), Pin.Name);
				PinObj->SetStringField(TEXT("type"), Pin.DataType);
				Result.Add(MakeShared<FJsonValueObject>(PinObj));
			}
		}
		return Result;
	}

	/**
	 * Convert the JSON property overrides of a node to the export text UDataflowScriptingSubsystem::SetNodeProperties takes.
	 * Property names are matched case-insensitively; JSON objects and arrays go through FJsonObjectConverter.
	 * Raises and returns false on invalid JSON, or on a value that cannot be converted.
	 */
	static bool JsonParamsToProperties(const FString& JsonParams, const UScriptStruct* NodeStruct, TMap<FString, FString>& OutProperties)
	{
		if (JsonParams.IsEmpty())
		{
			return true;
		}
		const TSharedPtr<FJsonObject> ParamsObj = ParseJsonObject(JsonParams);
		if (!ParamsObj.IsValid())
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("Error: Failed to parse JsonParams"));
			return false;
		}

		for (const TPair<FJsonObject::FStringType, TSharedPtr<FJsonValue>>& Pair : ParamsObj->Values)
		{
			// The key type depends on how FJsonObject stores its keys.
			const FString Key(Pair.Key);
			const FProperty* Property = nullptr;
			if (NodeStruct)
			{
				for (TFieldIterator<const FProperty> PropIt(NodeStruct, EFieldIteratorFlags::IncludeSuper); PropIt; ++PropIt)
				{
					if ((*PropIt)->GetName().Equals(Key, ESearchCase::IgnoreCase))
					{
						Property = *PropIt;
						break;
					}
				}
			}
			// An unknown property is passed on, so that the subsystem reports it along with the valid names
			const FString Name = Property ? Property->GetName() : Key;

			FString Text;
			switch (Pair.Value->Type)
			{
			case EJson::String:
				Text = Pair.Value->AsString();
				break;
			case EJson::Boolean:
				Text = Pair.Value->AsBool() ? TEXT("True") : TEXT("False");
				break;
			case EJson::Number:
			{
				const double Number = Pair.Value->AsNumber();
				const double Rounded = FMath::RoundToDouble(Number);
				if (Number == Rounded && FMath::Abs(Number) < 1e15)
				{
					Text = FString::Printf(TEXT("%lld"), static_cast<int64>(Rounded));
				}
				else
				{
					// SanitizeFloat keeps six decimals, which would turn e.g. 1e-7 into 0
					Text = FString::SanitizeFloat(Number);
					if (FCString::Atod(*Text) != Number)
					{
						Text = FString::Printf(TEXT("%.17g"), Number);
					}
				}
				break;
			}
			case EJson::Null:
				Text = TEXT("None");
				break;
			default:
			{
				// Objects and arrays: convert to a value of the property, then export it
				if (!Property)
				{
					UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Error: Property '%s' not found on node type"), *Key));
					return false;
				}
				void* Value = FMemory::Malloc(Property->GetSize(), Property->GetMinAlignment());
				Property->InitializeValue(Value);
				const bool bIsConverted = FJsonObjectConverter::JsonValueToUProperty(Pair.Value, const_cast<FProperty*>(Property), Value, 0, 0, false, nullptr);
				if (bIsConverted)
				{
					Property->ExportTextItem_Direct(Text, Value, nullptr, nullptr, PPF_None);
				}
				Property->DestroyValue(Value);
				FMemory::Free(Value);
				if (!bIsConverted)
				{
					UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Error: Failed to convert Json to property: %s"), *Key));
					return false;
				}
				break;
			}
			}
			OutProperties.Add(Name, Text);
		}
		return true;
	}

	/** The Dataflow type name for the variable types AddVariable has always accepted (e.g. "Float", "Vector", "Object:StaticMesh") */
	static FString ToDataflowType(const FString& Type)
	{
		static const TMap<FString, FString> PrimitiveTypes =
		{
			{ TEXT("Bool"),   TEXT("bool")    },
			{ TEXT("Int32"),  TEXT("int32")   },
			{ TEXT("Int64"),  TEXT("int64")   },
			{ TEXT("Float"),  TEXT("float")   },
			{ TEXT("Double"), TEXT("double")  },
			{ TEXT("Name"),   TEXT("FName")   },
			{ TEXT("String"), TEXT("FString") },
		};
		if (const FString* Primitive = PrimitiveTypes.Find(Type))
		{
			return *Primitive;
		}
		if (Type.StartsWith(TEXT("Object:")))
		{
			if (const UClass* Class = FindClass(FName(*Type.RightChop(7))))
			{
				return FString::Printf(TEXT("TObjectPtr<%s%s>"), Class->GetPrefixCPP(), *Class->GetName());
			}
			return Type;
		}
		if (!Type.Contains(TEXT("<")))
		{
			if (const UScriptStruct* Struct = FindNodeStruct(FName(*Type)))
			{
				return TEXT("F") + Struct->GetName();
			}
		}
		// Already a Dataflow type name, e.g. "float" or "TArray<int32>"
		return Type;
	}

	/**
	 * Resolve a UClass from a user-supplied name.
	 * Accepts short names ("ChaosClothAsset"), prefixed names ("UChaosClothAsset"),
	 * or full path names ("/Script/ChaosClothAssetEngine.ChaosClothAsset").
	 * Returns nullptr (and raises a script error) on failure.
	 */
	static UClass* ResolveDataflowCompatibleClass(const FString& ClassName)
	{
		if (ClassName.IsEmpty())
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("ClassName must be provided"));
			return nullptr;
		}

		// TryFindTypeSlow handles both full path names and short names without the U/A prefix
		// (UClass::GetName() omits the prefix). FindClass below covers the "UChaosClothAsset"
		// form where the caller included the prefix.
		UClass* Class = UClass::TryFindTypeSlow<UClass>(ClassName);
		if (!Class)
		{
			Class = FindClass(FName(*ClassName));
		}
		if (!Class)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("Unknown class '%s'"), *ClassName));
		}
		return Class;
	}

	/** A free package name for a new asset, made unique as the content browser does */
	static FString MakeUniquePackageName(const FString& Name, const FString& Path)
	{
		const FString TargetPath = Path.IsEmpty() ? TEXT("/Game") : Path;
		FString UniquePackageName;
		FString UniqueAssetName;
		FAssetToolsModule::GetModule().Get().CreateUniqueAssetName(TargetPath / Name, FString(), UniquePackageName, UniqueAssetName);
		return UniquePackageName;
	}
}

// ---------------------------------------------------------------------------
// Graph
// ---------------------------------------------------------------------------

FString UDataflowAgentToolset::CreateGraph(const FString& Name, const FString& Path)
{
	if (Name.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Name parameter must be provided"));
		return {};
	}
	UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting();
	const UDataflow* Graph = Scripting ? Scripting->CreateDataflow(DataflowAgentToolset::MakeUniquePackageName(Name, Path)) : nullptr;
	return Graph ? Graph->GetPathName() : FString();
}

FString UDataflowAgentToolset::GetGraphStructure(const UDataflow* Graph)
{
	UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting();
	if (!Scripting)
	{
		return {};
	}
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: No Dataflow asset provided"));
		return {};
	}
	UDataflow* MutableGraph = const_cast<UDataflow*>(Graph);

	TSharedPtr<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("name"), Graph->GetFName().ToString());

	TArray<TSharedPtr<FJsonValue>> NodesJson;
	TArray<TSharedPtr<FJsonValue>> ConnectionsJson;
	for (const FDataflowGraphSummary& Summary : Scripting->GetDataflowInfo(MutableGraph).Graphs)
	{
		const FDataflowGraphInfo GraphInfo = Scripting->GetGraphInfo(MutableGraph, Summary.Path);

		// Node name, pin and pin GUID by pin path and direction (pass-through pins share a path), to describe the links
		TMap<FString, TPair<FString, FString>> PinsByKey;
		TMap<FString, FGuid> PinGuids;
		for (const FDataflowNodeInfo& Node : GraphInfo.Nodes)
		{
			if (Node.bIsComment)
			{
				continue;
			}
			const UDataflowEdNode* EdNode = Cast<UDataflowEdNode>(DataflowAgentToolset::FindEdNode(MutableGraph, Node));
			const TSharedPtr<const FDataflowNode> DataflowNode = EdNode ? EdNode->GetDataflowNode() : nullptr;

			TSharedPtr<FJsonObject> NodeObj = MakeShared<FJsonObject>();
			NodeObj->SetStringField(TEXT("name"), Node.Name);
			NodeObj->SetStringField(TEXT("type"), DataflowNode ? DataflowNode->GetType().ToString() : Node.NodeType);
			NodeObj->SetStringField(TEXT("guid"), DataflowNode ? DataflowNode->GetGuid().ToString() : FString());
			NodeObj->SetNumberField(TEXT("posX"), Node.Position.X);
			NodeObj->SetNumberField(TEXT("posY"), Node.Position.Y);
			if (!Node.GraphPath.IsEmpty())
			{
				NodeObj->SetStringField(TEXT("subGraph"), Node.GraphPath);
			}
			NodeObj->SetArrayField(TEXT("inputPins"), DataflowAgentToolset::GetPinsJson(Node.Pins, TEXT("Input")));
			NodeObj->SetArrayField(TEXT("outputPins"), DataflowAgentToolset::GetPinsJson(Node.Pins, TEXT("Output")));
			NodesJson.Add(MakeShared<FJsonValueObject>(NodeObj));

			for (const FDataflowPinInfo& Pin : Node.Pins)
			{
				const FString Key = Pin.Path + TEXT("|") + Pin.Direction;
				PinsByKey.Add(Key, { Node.Name, Pin.Name });
				const bool bIsInput = Pin.Direction == TEXT("Input");
				const FDataflowConnection* Connection = !DataflowNode ? nullptr
					: bIsInput ? static_cast<const FDataflowConnection*>(DataflowNode->FindInput(FName(*Pin.Name)))
					: static_cast<const FDataflowConnection*>(DataflowNode->FindOutput(FName(*Pin.Name)));
				if (Connection)
				{
					PinGuids.Add(Key, Connection->GetGuid());
				}
			}
		}

		for (const FDataflowLinkInfo& Link : GraphInfo.Links)
		{
			const FString OutputKey = Link.OutputPinPath + TEXT("|Output");
			const FString InputKey = Link.InputPinPath + TEXT("|Input");
			const TPair<FString, FString>* Output = PinsByKey.Find(OutputKey);
			const TPair<FString, FString>* Input = PinsByKey.Find(InputKey);
			if (!Output || !Input)
			{
				continue;
			}
			TSharedPtr<FJsonObject> LinkObj = MakeShared<FJsonObject>();
			LinkObj->SetStringField(TEXT("fromNode"), Output->Key);
			LinkObj->SetStringField(TEXT("fromPin"), Output->Value);
			LinkObj->SetStringField(TEXT("fromPinGuid"), PinGuids.FindRef(OutputKey).ToString());
			LinkObj->SetStringField(TEXT("toNode"), Input->Key);
			LinkObj->SetStringField(TEXT("toPin"), Input->Value);
			LinkObj->SetStringField(TEXT("toPinGuid"), PinGuids.FindRef(InputKey).ToString());
			ConnectionsJson.Add(MakeShared<FJsonValueObject>(LinkObj));
		}
	}
	Root->SetArrayField(TEXT("nodes"), NodesJson);
	Root->SetArrayField(TEXT("connections"), ConnectionsJson);

	return DataflowAgentToolset::JsonObjectToString(Root);
}

// ---------------------------------------------------------------------------
// Node Types
// ---------------------------------------------------------------------------

FString UDataflowAgentToolset::ListNodeTypes(const bool bCommonOnly)
{
	UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting();
	if (!Scripting)
	{
		return {};
	}

	TArray<TSharedPtr<FJsonValue>> Result;
	for (const FDataflowNodeTypeInfo& NodeType : Scripting->ListNodeTypes(nullptr, FString()))
	{
		if (bCommonOnly && (NodeType.bIsDeprecated || NodeType.bIsExperimental)) continue;

		TSharedPtr<FJsonObject> NodeObj = MakeShared<FJsonObject>();
		NodeObj->SetStringField(TEXT("typeName"),    NodeType.NodeType);
		NodeObj->SetStringField(TEXT("displayName"), NodeType.DisplayName);
		NodeObj->SetStringField(TEXT("category"),    NodeType.Category);
		if (!NodeType.ToolTip.IsEmpty())
		{
			NodeObj->SetStringField(TEXT("tooltip"), NodeType.ToolTip);
		}
		NodeObj->SetBoolField(TEXT("isDeprecated"), NodeType.bIsDeprecated);
		NodeObj->SetBoolField(TEXT("isExperimental"), NodeType.bIsExperimental);
		Result.Add(MakeShared<FJsonValueObject>(NodeObj));
	}
	return DataflowAgentToolset::JsonArrayToString(Result);
}

FString UDataflowAgentToolset::GetNodeTypeSchema(const FString& TypeName)
{
	UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting();
	if (!Scripting)
	{
		return {};
	}
	const FDataflowNodeTypeInfo NodeType = Scripting->GetNodeTypeInfo(TypeName);
	if (NodeType.NodeType.IsEmpty())
	{
		return {};
	}

	TSharedPtr<FJsonObject> Schema = MakeShared<FJsonObject>();
	Schema->SetStringField(TEXT("typeName"),    NodeType.NodeType);
	Schema->SetStringField(TEXT("displayName"), NodeType.DisplayName);
	Schema->SetStringField(TEXT("category"),    NodeType.Category);
	Schema->SetStringField(TEXT("tooltip"),     NodeType.ToolTip);
	Schema->SetBoolField(TEXT("isDeprecated"), NodeType.bIsDeprecated);
	Schema->SetBoolField(TEXT("isExperimental"), NodeType.bIsExperimental);
	Schema->SetArrayField(TEXT("inputPins"), DataflowAgentToolset::GetPinsJson(NodeType.Pins, TEXT("Input")));
	Schema->SetArrayField(TEXT("outputPins"), DataflowAgentToolset::GetPinsJson(NodeType.Pins, TEXT("Output")));

	TArray<TSharedPtr<FJsonValue>> Properties;
	for (const FDataflowPropertyInfo& Property : NodeType.Properties)
	{
		TSharedPtr<FJsonObject> PropObj = MakeShared<FJsonObject>();
		PropObj->SetStringField(TEXT("name"), Property.Name);
		PropObj->SetStringField(TEXT("type"), Property.Type);
		PropObj->SetStringField(TEXT("default"), Property.Value);
		Properties.Add(MakeShared<FJsonValueObject>(PropObj));
	}
	Schema->SetArrayField(TEXT("properties"), Properties);

	return DataflowAgentToolset::JsonObjectToString(Schema);
}

// ---------------------------------------------------------------------------
// Nodes
// ---------------------------------------------------------------------------

UDataflowEdNode* UDataflowAgentToolset::AddNode(
	UDataflow* Graph,
	const FString& TypeName,
	const FString& NodeName,
	const FString& JsonParams,
	const int32 X,
	const int32 Y)
{
	UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting();
	if (!Scripting)
	{
		return nullptr;
	}

	TMap<FString, FString> Properties;
	if (!DataflowAgentToolset::JsonParamsToProperties(JsonParams, DataflowAgentToolset::FindNodeStruct(FName(*TypeName)), Properties))
	{
		return nullptr;
	}

	// A variable node is made for its variable, which UDataflowScriptingSubsystem takes in the node type
	FString NodeType = TypeName;
	FString VariableName;
	if (TypeName == FGetDataflowVariableNode::StaticType().ToString() && Properties.RemoveAndCopyValue(TEXT("VariableName"), VariableName))
	{
		NodeType = TEXT("Variable/") + VariableName;
	}

	const FDataflowNodeInfo Node = Scripting->AddNode(Graph, FString(), NodeType, NodeName, FVector2D(X, Y));
	if (Node.Path.IsEmpty())
	{
		return nullptr;
	}
	if (!Properties.IsEmpty() && Scripting->SetNodeProperties(Graph, Node.Path, Properties).Path.IsEmpty())
	{
		Scripting->RemoveNodes(Graph, { Node.Path });
		return nullptr;
	}
	return Cast<UDataflowEdNode>(DataflowAgentToolset::FindEdNode(Graph, Node));
}

void UDataflowAgentToolset::UpdateNode(UDataflowEdNode* Node, const FString& JsonParams)
{
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: No EdNode provided"));
		return;
	}
	UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting();
	const TSharedPtr<FDataflowNode> DataflowNode = Node->GetDataflowNode();
	TMap<FString, FString> Properties;
	if (Scripting && DataflowNode &&
		DataflowAgentToolset::JsonParamsToProperties(JsonParams, DataflowNode->TypedScriptStruct(), Properties) && !Properties.IsEmpty())
	{
		Scripting->SetNodeProperties(DataflowAgentToolset::GetDataflowFromEdNode(Node), DataflowAgentToolset::GetNodePath(Node), Properties);
	}
}

FString UDataflowAgentToolset::GetNodeInfo(UDataflowEdNode* Node)
{
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: No EdNode provided"));
		return {};
	}
	UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting();
	if (!Scripting)
	{
		return {};
	}
	const FDataflowNodeInfo NodeInfo = Scripting->GetNodeInfo(DataflowAgentToolset::GetDataflowFromEdNode(Node), DataflowAgentToolset::GetNodePath(Node));
	if (NodeInfo.Path.IsEmpty())
	{
		return {};
	}
	const TSharedPtr<const FDataflowNode> DataflowNode = Node->GetDataflowNode();

	TSharedPtr<FJsonObject> Info = MakeShared<FJsonObject>();
	Info->SetStringField(TEXT("name"),    NodeInfo.Name);
	Info->SetStringField(TEXT("guid"),    Node->GetDataflowNodeGuid().ToString());
	Info->SetNumberField(TEXT("posX"),    NodeInfo.Position.X);
	Info->SetNumberField(TEXT("posY"),    NodeInfo.Position.Y);
	Info->SetStringField(TEXT("type"),        DataflowNode ? DataflowNode->GetType().ToString() : NodeInfo.NodeType);
	Info->SetStringField(TEXT("displayName"), NodeInfo.DisplayName);
	Info->SetStringField(TEXT("category"),    NodeInfo.Category);
	Info->SetArrayField(TEXT("inputPins"), DataflowAgentToolset::GetPinsJson(NodeInfo.Pins, TEXT("Input")));
	Info->SetArrayField(TEXT("outputPins"), DataflowAgentToolset::GetPinsJson(NodeInfo.Pins, TEXT("Output")));

	TSharedPtr<FJsonObject> Props = MakeShared<FJsonObject>();
	for (const FDataflowPropertyInfo& Property : NodeInfo.Properties)
	{
		Props->SetStringField(Property.Name, Property.Value);
	}
	Info->SetObjectField(TEXT("properties"), Props);

	return DataflowAgentToolset::JsonObjectToString(Info);
}

void UDataflowAgentToolset::RepositionNode(UDataflowEdNode* Node, const int32 X, const int32 Y)
{
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: No EdNode provided"));
		return;
	}
	if (UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting())
	{
		Scripting->SetNodePosition(DataflowAgentToolset::GetDataflowFromEdNode(Node), DataflowAgentToolset::GetNodePath(Node), FVector2D(X, Y));
	}
}

void UDataflowAgentToolset::RemoveNode(UDataflow* Graph, UDataflowEdNode* Node)
{
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: No Dataflow asset provided"));
		return;
	}
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: No EdNode provided"));
		return;
	}
	if (DataflowAgentToolset::GetDataflowFromEdNode(Node) != Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: Node does not belong to the provided graph"));
		return;
	}
	if (UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting())
	{
		Scripting->RemoveNodes(Graph, { DataflowAgentToolset::GetNodePath(Node) });
	}
}

void UDataflowAgentToolset::ExecuteNodeFunction(UDataflowEdNode* Node, const FString& FunctionName)
{
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: No EdNode provided"));
		return;
	}
	if (UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting())
	{
		Scripting->ExecuteNodeFunction(DataflowAgentToolset::GetDataflowFromEdNode(Node), DataflowAgentToolset::GetNodePath(Node), FunctionName);
	}
}

// ---------------------------------------------------------------------------
// Connections
// ---------------------------------------------------------------------------

void UDataflowAgentToolset::ConnectNodePins(
	UDataflowEdNode* FromNode, const FString& FromPin,
	UDataflowEdNode* ToNode,   const FString& ToPin)
{
	if (!FromNode || !ToNode)
	{
		UKismetSystemLibrary::RaiseScriptError(!FromNode ? TEXT("Error: FromNode is null") : TEXT("Error: ToNode is null"));
		return;
	}
	if (DataflowAgentToolset::GetDataflowFromEdNode(FromNode) != DataflowAgentToolset::GetDataflowFromEdNode(ToNode))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: Both nodes must belong to the same Dataflow graph"));
		return;
	}
	if (UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting())
	{
		Scripting->AddLink(DataflowAgentToolset::GetDataflowFromEdNode(FromNode),
			DataflowAgentToolset::GetNodePath(FromNode) + TEXT(".") + FromPin, DataflowAgentToolset::GetNodePath(ToNode) + TEXT(".") + ToPin);
	}
}

void UDataflowAgentToolset::DisconnectNodePins(
	UDataflowEdNode* FromNode, const FString& FromPin,
	UDataflowEdNode* ToNode,   const FString& ToPin)
{
	if (!FromNode || !ToNode)
	{
		UKismetSystemLibrary::RaiseScriptError(!FromNode ? TEXT("Error: FromNode is null") : TEXT("Error: ToNode is null"));
		return;
	}
	if (DataflowAgentToolset::GetDataflowFromEdNode(FromNode) != DataflowAgentToolset::GetDataflowFromEdNode(ToNode))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: Both nodes must belong to the same Dataflow graph"));
		return;
	}
	if (UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting())
	{
		Scripting->RemoveLink(DataflowAgentToolset::GetDataflowFromEdNode(FromNode),
			DataflowAgentToolset::GetNodePath(FromNode) + TEXT(".") + FromPin, DataflowAgentToolset::GetNodePath(ToNode) + TEXT(".") + ToPin);
	}
}

// ---------------------------------------------------------------------------
// Variables
// ---------------------------------------------------------------------------

FString UDataflowAgentToolset::ListVariables(const UDataflow* Graph)
{
	UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting();
	if (!Scripting)
	{
		return {};
	}
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: No Dataflow asset provided"));
		return {};
	}

	TArray<TSharedPtr<FJsonValue>> Result;
	for (const FDataflowVariableInfo& Variable : Scripting->GetDataflowInfo(const_cast<UDataflow*>(Graph)).Variables)
	{
		TSharedPtr<FJsonObject> VarObj = MakeShared<FJsonObject>();
		VarObj->SetStringField(TEXT("name"), Variable.Name);
		VarObj->SetStringField(TEXT("type"), Variable.DataType);
		VarObj->SetStringField(TEXT("value"), Variable.DefaultValue);
		Result.Add(MakeShared<FJsonValueObject>(VarObj));
	}
	return DataflowAgentToolset::JsonArrayToString(Result);
}

FString UDataflowAgentToolset::AddVariable(UDataflow* Graph, const FString& Name, const FString& Type)
{
	if (Type.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: Type must be provided"));
		return {};
	}
	UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting();
	return Scripting ? Scripting->AddVariable(Graph, Name, DataflowAgentToolset::ToDataflowType(Type), FString()) : FString();
}

void UDataflowAgentToolset::RemoveVariable(UDataflow* Graph, const FString& Name)
{
	if (UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting())
	{
		Scripting->RemoveVariable(Graph, Name);
	}
}

void UDataflowAgentToolset::SetVariable(UDataflow* Graph, const FString& Name, const FString& Value)
{
	if (UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting())
	{
		Scripting->SetVariableDefaultValue(Graph, Name, Value);
	}
}

// ---------------------------------------------------------------------------
// Comments
// ---------------------------------------------------------------------------

FString UDataflowAgentToolset::AddCommentBox(
	UDataflow* Graph,
	const TArray<UDataflowEdNode*>& Nodes,
	const FString& Comment,
	FLinearColor Color)
{
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: No Dataflow asset provided"));
		return {};
	}
	if (Nodes.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: Nodes array must not be empty"));
		return {};
	}

	// Compute bounding box around provided nodes
	int32 MinX = INT_MAX, MinY = INT_MAX, MaxX = INT_MIN, MaxY = INT_MIN;
	const UEdGraph* EdGraph = nullptr;
	for (const UDataflowEdNode* Node : Nodes)
	{
		if (!Node) continue;
		const int32 NodeW = 200;
		const int32 NodeH = 100;
		MinX = FMath::Min(MinX, Node->NodePosX);
		MinY = FMath::Min(MinY, Node->NodePosY);
		MaxX = FMath::Max(MaxX, Node->NodePosX + NodeW);
		MaxY = FMath::Max(MaxY, Node->NodePosY + NodeH);
		EdGraph = EdGraph ? EdGraph : Node->GetGraph();
	}
	if (MinX > MaxX || MinY > MaxY)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: Invalid bounds for nodes"));
		return {};
	}

	const int32 Padding = 50;
	MinX -= Padding; MinY -= Padding;
	MaxX += Padding; MaxY += Padding;

	UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting();
	if (!Scripting)
	{
		return {};
	}
	const FDataflowNodeInfo CommentInfo = Scripting->AddComment(Graph, DataflowAgentToolset::GetGraphPath(EdGraph), Comment,
		FVector2D(MinX, MinY), FVector2D(MaxX - MinX, MaxY - MinY), Color);
	const UEdGraphNode* CommentNode = CommentInfo.Path.IsEmpty() ? nullptr : DataflowAgentToolset::FindEdNode(Graph, CommentInfo);
	return CommentNode ? CommentNode->NodeGuid.ToString() : FString();
}

void UDataflowAgentToolset::RemoveCommentBox(UDataflow* Graph, const FString& CommentId)
{
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: No Dataflow asset provided"));
		return;
	}
	if (CommentId.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: CommentId must be provided"));
		return;
	}

	// Find the comment node by GUID, in the main graph and the sub-graphs
	TArray<const UEdGraph*> EdGraphs = { Graph };
	for (const TObjectPtr<UDataflowSubGraph>& SubGraph : Graph->GetSubGraphs())
	{
		if (SubGraph)
		{
			EdGraphs.Add(SubGraph);
		}
	}
	for (const UEdGraph* EdGraph : EdGraphs)
	{
		for (const UEdGraphNode* Node : EdGraph->Nodes)
		{
			if (Cast<UEdGraphNode_Comment>(Node) && Node->NodeGuid.ToString() == CommentId)
			{
				if (UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting())
				{
					Scripting->RemoveNodes(Graph, { DataflowAgentToolset::GetNodePath(Node) });
				}
				return;
			}
		}
	}
	UKismetSystemLibrary::RaiseScriptError(FString::Printf(
		TEXT("Error: No comment node found with ID '%s'"), *CommentId));
}

// ---------------------------------------------------------------------------
// Assets
// ---------------------------------------------------------------------------

FString UDataflowAgentToolset::ListDataflowCompatibleAssetTypes()
{
	UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting();
	if (!Scripting)
	{
		return {};
	}

	TArray<TSharedPtr<FJsonValue>> Result;
	for (const FDataflowAssetClassInfo& ClassInfo : Scripting->ListDataflowAssetClasses())
	{
		if (!ClassInfo.bCanCreate)
		{
			continue;
		}
		const UClass* Class = ClassInfo.Class;
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("className"), Class->GetName());
		Entry->SetStringField(TEXT("displayName"), Class->GetDisplayNameText().ToString());
		Entry->SetStringField(TEXT("modulePath"), Class->GetPathName());
		Result.Add(MakeShared<FJsonValueObject>(Entry));
	}
	return DataflowAgentToolset::JsonArrayToString(Result);
}

namespace DataflowAgentToolset
{
	/** Shared implementation for CreateDataflowCompatibleAsset and CreateDataflowCompatibleAssetFromTemplate */
	static FString CreateDataflowCompatibleAssetImpl(
		const FString& ClassName,
		const FString& Name,
		const FString& Path,
		const FString& TemplateId)
	{
		if (Name.IsEmpty())
		{
			UKismetSystemLibrary::RaiseScriptError(TEXT("Name parameter must be provided"));
			return {};
		}
		UClass* const Class = ResolveDataflowCompatibleClass(ClassName);
		UDataflowScriptingSubsystem* Scripting = Class ? GetScripting() : nullptr;
		const UObject* Asset = Scripting ? Scripting->CreateAssetWithDataflow(Class, MakeUniquePackageName(Name, Path), TemplateId) : nullptr;
		return Asset ? Asset->GetPathName() : FString();
	}
}

FString UDataflowAgentToolset::CreateDataflowCompatibleAsset(
	const FString& ClassName,
	const FString& Name,
	const FString& Path)
{
	return DataflowAgentToolset::CreateDataflowCompatibleAssetImpl(ClassName, Name, Path, FString());
}

FString UDataflowAgentToolset::CreateDataflowCompatibleAssetFromTemplate(
	const FString& ClassName,
	const FString& Name,
	const FString& Path,
	const FString& TemplateId)
{
	return DataflowAgentToolset::CreateDataflowCompatibleAssetImpl(ClassName, Name, Path, TemplateId);
}

// ---------------------------------------------------------------------------
// Templates
// ---------------------------------------------------------------------------

FString UDataflowAgentToolset::ListDataflowTemplatesForAssetClass(
	const FString& ClassName,
	const bool bIncludeBlank)
{
	UClass* const Class = DataflowAgentToolset::ResolveDataflowCompatibleClass(ClassName);
	UDataflowScriptingSubsystem* Scripting = Class ? DataflowAgentToolset::GetScripting() : nullptr;
	if (!Scripting)
	{
		return {};
	}

	TArray<TSharedPtr<FJsonValue>> Result;
	auto AddEntry = [&Result](const FString& TemplateId, const FString& DisplayName, const FString& ToolTip)
	{
		TSharedPtr<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("templateId"), TemplateId);
		Entry->SetStringField(TEXT("displayName"), DisplayName);
		Entry->SetStringField(TEXT("tooltip"), ToolTip);
		Result.Add(MakeShared<FJsonValueObject>(Entry));
	};
	if (bIncludeBlank)
	{
		// An empty id gives an empty graph, in AssignDataflowTemplate and CreateDataflowCompatibleAssetFromTemplate
		AddEntry(FString(), TEXT("Blank"), TEXT("An empty Dataflow graph"));
	}
	for (const FDataflowTemplateInfo& Template : Scripting->ListDataflowTemplates(Class))
	{
		AddEntry(Template.TemplatePath, Template.DisplayName, Template.ToolTip);
	}
	return DataflowAgentToolset::JsonArrayToString(Result);
}

void UDataflowAgentToolset::AssignDataflowTemplate(UObject* Asset, const FString& TemplateId)
{
	if (UDataflowScriptingSubsystem* Scripting = DataflowAgentToolset::GetScripting())
	{
		Scripting->SetDataflowFromTemplate(Asset, TemplateId);
	}
}

bool UDataflowAgentToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}
