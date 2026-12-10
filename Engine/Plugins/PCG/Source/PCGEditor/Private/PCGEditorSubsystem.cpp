// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "PCGEditorSubsystem.h"

#include "PCGAttributePropertySelectorConverter.h"
#include "Subsystems/SubsystemCollection.h"
#include "ToolsetRegistry/ToolsetRegistry.h"
#include "ToolsetRegistry/ToolsetRegistrySubsystem.h"

#include "PCGAssetExporterUtils.h"
#include "PCGComponent.h"
#include "PCGData.h"
#include "PCGDataAsset.h"
#include "PCGDefaultActorExecutionSource.h"
#include "PCGEditorScriptingLibrary.h"
#include "PCGEditorUtils.h"
#include "PCGGraph.h"
#include "PCGGraphExecutionInspection.h"
#include "PCGGraphExecutionRegistry.h"
#include "PCGGraphExecutionStateInterface.h"
#include "PCGModule.h"
#include "PCGNode.h"
#include "PCGPin.h"
#include "PCGSettings.h"
#include "PCGSubgraph.h"
#include "PCGVolume.h"
#include "Data/PCGTexture2DBaseData.h"
#include "Editor/IPCGEditorModule.h"
#include "Elements/PCGFilterByType.h"
#include "Graph/PCGStackContext.h"
#include "Helpers/PCGHelpers.h"
#include "Helpers/PCGPropertyHelpers.h"
#include "Helpers/PCGSubgraphHelpers.h"
#include "Metadata/PCGAttributePropertySelector.h"
#include "RuntimeGen/PCGRuntimeGenExecutionSource.h"
#include "RuntimeGen/PCGRuntimeGenScheduler.h"
#include "Subsystems/PCGSubsystem.h"
#include "Compute/Data/PCGProxyForGPUData.h"
#include "Data/DataView/PCGDataView.h"
#include "Data/DataView/PCGDataViewData.h"
#include "Data/DataView/PCGDataViewNativeJsonConverters.h"
#include "Elements/IO/PCGSaveAssetElement.h"

#include "AssetToolsModule.h"
#include "CoreGlobals.h"
#include "Editor.h"
#include "EditorModeManager.h"
#include "EngineUtils.h"
#include "IAssetTools.h"
#include "InteractiveToolManager.h"
#include "JsonObjectConverter.h"
#include "LevelEditorSubsystem.h"
#include "ScopedTransaction.h"
#include "ActorFactories/ActorFactory.h"
#include "Algo/AnyOf.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AsyncFunctionResult/AsyncFunctionResult.h"
#include "AsyncFunctionResult/AsyncFunctionResultUtils.h"
#include "AsyncFunctionResult/AsyncFunctionResultVoid.h"
#include "Builders/CubeBuilder.h"
#include "Components/BrushComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Math/IntRect.h"
#include "Misc/App.h"
#include "Misc/Guid.h"
#include "Misc/PackageName.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "StructUtils/InstancedStruct.h"
#include "StructUtils/PropertyBag.h"
#include "Subsystems/EditorActorSubsystem.h"
#include "Templates/SharedPointer.h"
#include "ToolsetRegistry/ToolsetJsonConverter.h"
#include "ToolsetRegistry/ToolsetLibrary.h"
#include "UObject/GCObject.h"
#include "UObject/ObjectPtr.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

namespace PCGEditorScripting
{
	FIntRect GetNodesBoundBox(const TArray<UPCGNode*>& Nodes)
	{
		const FIntPoint NodeSafeSize(200, 100);
		TArray<FIntRect> NodeBoxes;
		Algo::Transform(Nodes, NodeBoxes, [&NodeSafeSize](const UPCGNode* Node) -> FIntRect
		{
			FIntPoint NodePos{Node->PositionX, Node->PositionY};
			return FIntRect(NodePos, NodePos + NodeSafeSize);
		});

		FIntRect CommentBox = NodeBoxes[0];
		for (const FIntRect& NodeBox : NodeBoxes)
		{
			CommentBox.Union(NodeBox);
		}

		CommentBox.InflateRect(50);

		return CommentBox;
	}

	bool SafeRenameNode(UPCGNode* Node, const FString& NewName)
	{
		// Only do the real call if the test succeeds.
		return Node->Rename(*NewName, nullptr, REN_Test) && Node->Rename(*NewName);
	}

	TOptional<TArray<UPCGNode*>> TryAddConversionNodes(UPCGGraph* Graph, UPCGPin* OutPin, UPCGPin* InPin)
	{
		check(Graph && OutPin && InPin);
		const FPCGDataTypeRegistry& Registry = FPCGModule::GetConstDataTypeRegistry();
		const FPCGDataTypeIdentifier UpstreamTypes = OutPin->GetCurrentTypesID();
		const FPCGDataTypeIdentifier DownstreamTypes = InPin->GetCurrentTypesID();

		for (const FPCGDataTypeBaseId& Id : UpstreamTypes.GetIds())
		{
			if (const FPCGDataTypeInfo* Info = Registry.GetTypeInfo(Id))
			{
				if (TOptional<TArray<UPCGNode*>> Nodes = Info->AddConversionNodesTo(UpstreamTypes, DownstreamTypes, Graph, OutPin, InPin))
				{
					return Nodes;
				}
			}
		}

		for (const FPCGDataTypeBaseId& Id : DownstreamTypes.GetIds())
		{
			if (const FPCGDataTypeInfo* Info = Registry.GetTypeInfo(Id))
			{
				if (TOptional<TArray<UPCGNode*>> Nodes = Info->AddConversionNodesFrom(UpstreamTypes, DownstreamTypes, Graph, OutPin, InPin))
				{
					return Nodes;
				}
			}
		}

		return {};
	}
}

// Graph -----------------------------------------------------------------------------------------------------------
UPCGGraph* UPCGEditorSubsystem::CreateGraph(const FString& Name, const FString& Path)
{
	if (Name.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError("Name parameter must be provided");
		return nullptr;
	}

	FAssetToolsModule& AssetToolsModule = FAssetToolsModule::GetModule();
	FString GraphUniqueAssetName;
	FString GraphPackageNameToUse;
	const FString FullPath = Path / Name;
	AssetToolsModule.Get().CreateUniqueAssetName(FullPath, FString(), GraphPackageNameToUse, GraphUniqueAssetName);
	const FString PackagePath = FPackageName::GetLongPackagePath(GraphPackageNameToUse);

	if (!UToolsetLibrary::ValidateAssetPath(PackagePath))
	{
		return nullptr;
	}

	UObject* NewAsset = AssetToolsModule.Get().CreateAsset(GraphUniqueAssetName, PackagePath, UPCGGraph::StaticClass(), nullptr);
	UPCGGraph* Graph = Cast<UPCGGraph>(NewAsset);

	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Could not create PCG Graph");
		return nullptr;
	}

	[[maybe_unused]] bool bDummy = Graph->MarkPackageDirty();
	return Graph;
}

UPCGGraph* UPCGEditorSubsystem::CollapseNodesToSubgraph(UPCGGraph* Graph, const TArray<UPCGNode*>& Nodes, const FString& Name, const FString& AssetPath)
{
	if (!IsValid(Graph) || Name.TrimStartAndEnd().IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Supply a valid graph and a nonempty subgraph name."));
		return nullptr;
	}

	if (!AssetPath.IsEmpty() && !UToolsetLibrary::ValidateAssetPath(AssetPath))
	{
		return nullptr;
	}

	const FString ObjectPath = AssetPath.IsEmpty() ? FString() : (AssetPath / Name) + TEXT(".") + Name;
	FText FailReason;
	UPCGGraph* NewGraph = PCGEditorUtils::CollapseNodesToSubgraph(Graph, Nodes, {}, FailReason, ObjectPath, FText::AsCultureInvariant(Name));
	if (!NewGraph)
	{
		UKismetSystemLibrary::RaiseScriptError(FailReason.ToString());
	}

	return NewGraph;
}

TArray<UPCGGraph*> UPCGEditorSubsystem::ListEmbeddedSubgraphs(UPCGGraph* Graph)
{
	if (!IsValid(Graph))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Supply a valid PCG graph."));
		return {};
	}

	UPCGGraph* RootGraph = Graph->IsEmbeddedSubgraph() ? Graph->GetEmbeddedParentGraph() : Graph;
	TArray<UPCGGraph*> Result;
	for (UPCGGraph* EmbeddedGraph : RootGraph->GetEmbeddedSubgraphs())
	{
		Result.Add(EmbeddedGraph);
	}

	return Result;
}

bool UPCGEditorSubsystem::RenameEmbeddedSubgraph(UPCGGraph* EmbeddedGraph, const FString& Name)
{
	FText FailReason;
	if (!PCGEditorUtils::RenameEmbeddedSubgraph(EmbeddedGraph, FText::AsCultureInvariant(Name), FailReason))
	{
		UKismetSystemLibrary::RaiseScriptError(FailReason.ToString());
		return false;
	}

	return true;
}

bool UPCGEditorSubsystem::DeleteEmbeddedSubgraph(UPCGGraph* EmbeddedGraph, bool bAllowReferenced)
{
	FText FailReason;
	if (!PCGEditorUtils::DeleteEmbeddedSubgraph(EmbeddedGraph, FailReason, bAllowReferenced))
	{
		UKismetSystemLibrary::RaiseScriptError(FailReason.ToString());
		return false;
	}

	return true;
}

void UPCGEditorSubsystem::SetGraphAutomaticRegenerationPaused(UPCGGraph* Graph, bool bPaused)
{
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph not found");
		return;
	}

	if (Graph->NotificationsForEditorArePausedByUser() != bPaused)
	{
		Graph->ToggleUserPausedNotificationsForEditor();
	}
}

bool UPCGEditorSubsystem::IsGraphAutomaticRegenerationPaused(const UPCGGraph* Graph)
{
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph not found");
		return false;
	}

	return Graph->NotificationsForEditorArePausedByUser();
}

// Graph Params -----------------------------------------------------------------------------------------------------
FPCGGraphStructure UPCGEditorSubsystem::GetGraphStructure(const UPCGGraph* Graph)
{
	using namespace PCGEditorScripting;
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph not found");
		return {};
	}

	FPCGGraphStructure Result;
	Result.Name = Graph->GetFName().ToString();
	Result.Description = Graph->Description.ToString();
	Result.Nodes = Graph::GetGraphNodesInfo(Graph);
	Result.Edges = Graph::GetGraphEdges(Graph);
	return Result;
}

void UPCGEditorSubsystem::SetGraphParams(UPCGGraph* Graph, const TArray<FPCGParamDefinition>& Params)
{
	using namespace PCGEditorScripting;
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph not found");
		return;
	}

	TArray<FPropertyBagPropertyDesc> NewDescs;
	FString DefaultValueFields;
	for (const FPCGParamDefinition& Param : Params)
	{
		FPropertyBagPropertyDesc NewDesc = PCGPropertyHelpers::CreatePropertyBagDescWithMetadataType(Param.Name, Param.Type);
		// Assign IDs before the bag type is hashed so serialization preserves its identity.
		NewDesc.ID = FGuid::NewGuid();
		NewDesc.SetMetaData(TEXT("ToolTip"), Param.Description);
		NewDesc.ContainerTypes = FPropertyBagContainerTypes{Param.ContainerType};
		NewDescs.Add(NewDesc);

		// Native property-bag initialization provides correct defaults (zero/identity) for every
		// supported type, so we only need to override when the caller supplied a custom value.
		if (Param.DefaultValueJson.IsEmpty())
		{
			continue;
		}

		if (!DefaultValueFields.IsEmpty())
		{
			DefaultValueFields += TEXT(",");
		}

		DefaultValueFields += FString::Printf(TEXT("\"%s\":%s"), *Param.Name.ToString(), *Param.DefaultValueJson);
	}

	EPropertyBagAlterationResult Result = Graph->AddUserParameters(NewDescs);
	if (Result != EPropertyBagAlterationResult::Success)
	{
		FString ResultValue = StaticEnum<EPropertyBagAlterationResult>()->GetNameStringByValue(static_cast<int64>(Result));
		FString ErrorMessage = FString::Format(TEXT("Error: Adding parameters failed due to -> {0}"), {ResultValue});
		UKismetSystemLibrary::RaiseScriptError(ErrorMessage);
		return;
	}

	bool bSuccess = true;
	if (!DefaultValueFields.IsEmpty())
	{
		// Wrap as {"UserParameters": {...}} so SetObjectProperties descends into the graph's bag.
		const FString FullJson = FString::Printf(TEXT("{\"UserParameters\":{%s}}"), *DefaultValueFields);
		bSuccess = UToolsetLibrary::SetObjectProperties(Graph, FullJson, ESetObjectPropertiesFlags::BypassContainerCheck);
	}

	Graph->OnGraphParametersChanged(EPCGGraphParameterEvent::MultiplePropertiesAdded, NAME_None);

	if (!bSuccess)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("SetGraphParams failed"));
	}
}

void UPCGEditorSubsystem::RemoveGraphParams(UPCGGraph* Graph, const TArray<FName>& ParamNames)
{
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph not found");
		return;
	}

	FInstancedPropertyBag* PropertyBag = Graph->GetMutableUserParametersStruct_Unsafe();
	if (!PropertyBag)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph has no user parameters bag");
		return;
	}

	EPropertyBagAlterationResult Result = PropertyBag->RemovePropertiesByName(ParamNames);
	if (Result != EPropertyBagAlterationResult::Success)
	{
		FString ResultValue = StaticEnum<EPropertyBagAlterationResult>()->GetNameStringByValue(static_cast<int64>(Result));
		FString ErrorMessage = FString::Format(TEXT("Error: Removing parameters failed due to -> {0}"), {ResultValue});
		UKismetSystemLibrary::RaiseScriptError(ErrorMessage);
		return;
	}

	Graph->OnGraphParametersChanged(EPCGGraphParameterEvent::RemovedUsed, NAME_None);
	return;
}

FPCGGraphSchema UPCGEditorSubsystem::GetGraphSchema(const UPCGGraph* Graph)
{
	using namespace PCGEditorScripting;
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph not found");
		return {};
	}

	FPCGGraphSchema Result;
	Result.Name = Graph->GetFName().ToString();

	FInstancedPropertyBag FilteredBag = Graph::GetGraphParams(Graph);
	if (const UPropertyBag* BagStruct = FilteredBag.GetPropertyBagStruct())
	{
		TSharedPtr<FJsonObject> ParamsSchema = Json::ParseJson(UToolsetLibrary::ListStructProperties(BagStruct, /*bUserVisiblePropertiesOnly=*/false));
		if (!ParamsSchema)
		{
			UKismetSystemLibrary::RaiseScriptError("Error: Failed to generate graph parameter schema");
			return {};
		}

		FJsonObjectConverter::CustomExportCallback ExportCallback;
		ExportCallback.BindLambda([](FProperty* Property, const void* Value) -> TSharedPtr<FJsonValue>
		{
			if (UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get())
			{
				if (TSharedPtr<UE::ToolsetRegistry::FToolsetJsonConverter> Converter = Registry->GetConverterForProperty(Property))
				{
					return Converter->PropertyToJsonData(Property, Value);
				}
			}

			return nullptr;
		});

		// The bag type is shared between graphs; its constructed defaults do not contain this graph's authored values.
		for (const FPropertyBagPropertyDesc& Desc : BagStruct->GetPropertyDescs())
		{
			const TSharedPtr<FJsonObject>* PropertySchema = nullptr;
			if (!Desc.CachedProperty || !ParamsSchema->TryGetObjectField(Desc.CachedProperty->GetAuthoredName(), PropertySchema))
			{
				continue;
			}

			FProperty* Property = const_cast<FProperty*>(Desc.CachedProperty);
			const void* Value = Property->ContainerPtrToValuePtr<void>(FilteredBag.GetValue().GetMemory());
			TSharedPtr<FJsonValue> DefaultValue = FJsonObjectConverter::UPropertyToJsonValue(Property, Value, 0, CPF_Deprecated, &ExportCallback);
			if (!DefaultValue)
			{
				UKismetSystemLibrary::RaiseScriptError("Error: Failed to serialize graph parameter default");
				return {};
			}

			(*PropertySchema)->SetField(TEXT("default"), MoveTemp(DefaultValue));
		}

		Result.GraphParamsSchema = Json::ToJsonString(ParamsSchema);
	}

	Result.InputPins = Graph::GetNodePinsSchema(Graph->GetInputNode()->OutputPinProperties());
	Result.OutputPins = Graph::GetNodePinsSchema(Graph->GetOutputNode()->InputPinProperties());
	return Result;
}

FString UPCGEditorSubsystem::GetGraphDescription(const UPCGGraph* Graph)
{
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph not found");
		return {};
	}
	return Graph->Description.ToString();
}

void UPCGEditorSubsystem::SetGraphDescription(UPCGGraph* Graph, const FString& Description)
{
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph not found");
		return;
	}

	FScopedTransaction Transaction(INVTEXT("SetGraphDescriptionToolCall"));
	Graph->Modify();
	Graph->Description = FText::FromString(Description);
	[[maybe_unused]] bool bDummy = Graph->MarkPackageDirty();
	return;
}

// Graph Instance --------------------------------------------------------------------------------------------------
TArray<FPCGGraphInstanceInfo> UPCGEditorSubsystem::ListGraphInstances()
{
	TArray<FPCGGraphInstanceInfo> Result;
	const UWorld* World = GEditor ? GEditor->GetEditorWorldContext(true).World() : nullptr;
	if (!World)
	{
		return Result;
	}

	for (TActorIterator<APCGVolume> It(World); It; ++It)
	{
		APCGVolume* PCGVolume = *It;
		if (!PCGVolume || !PCGVolume->PCGComponent)
		{
			continue;
		}

		if (UPCGGraphInstance* GraphInstance = PCGVolume->PCGComponent->GetGraphInstance())
		{
			FPCGGraphInstanceInfo Info;
			Info.Actor = PCGVolume;
			Info.Graph = PCGVolume->PCGComponent->GetGraph();
			Result.Add(Info);
		}
	}
	return Result;
}

FPCGGraphInstanceInfo UPCGEditorSubsystem::SpawnGraphInstance(UPCGGraph* Graph, const FString& Name, const FTransform& Transform, const FString& JsonParams)
{
	using namespace PCGEditorScripting;
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph not found");
		return {};
	}

	UWorld* World = GEditor ? GEditor->GetEditorWorldContext(true).World() : nullptr;
	if (!World)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: EditorWorldContext not found");
		return {};
	}

	FActorSpawnParameters ActorSpawnParams;
	const FName ActorName(Name);
	ActorSpawnParams.Name = MakeUniqueObjectName(World, APCGVolume::StaticClass(), ActorName, EUniqueObjectNameOptions::UniversallyUnique);
	ActorSpawnParams.InitialActorLabel = Name;

	APCGVolume* PCGVolume = World->SpawnActor<APCGVolume>(Transform.GetLocation(), Transform.Rotator(), ActorSpawnParams);
	if (!PCGVolume)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Spawning PCGVolume in the world failed");
		return {};
	}

	PCGVolume->SetActorScale3D(Transform.GetScale3D());
	PCGVolume->SetActorLabel(Name);

	// Using ActorFactory/CubeBuilder to create valid BrushComp with valid bounds
	// editor-equivalent to drag & drop.
	// Makes it possible to render with custom depth stencil.
	UCubeBuilder* CubeBuilder = NewObject<UCubeBuilder>(GetTransientPackage());
	CubeBuilder->X = 200.f;
	CubeBuilder->Y = 200.f;
	CubeBuilder->Z = 200.f;
	CubeBuilder->Hollow = false;

	UActorFactory::CreateBrushForVolumeActor(PCGVolume, CubeBuilder);
	if (UBrushComponent* BrushComp = PCGVolume->GetBrushComponent())
	{
		BrushComp->ReregisterComponent();
		BrushComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		BrushComp->SetCanEverAffectNavigation(false);
	}

	// Set the PCG Component on the graph
	UPCGComponent* Component = PCGVolume->PCGComponent;
	if (!Component)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Could not find PCG Component on PCGVolume");
		PCGVolume->Destroy();
		return {};
	}

	Component->SetGraph(Graph);

	// Finally, set it's graph params
	if (!JsonParams.IsEmpty())
	{
		if (!Graph::SetGraphInstanceParams(Component->GetGraphInstance(), JsonParams))
		{
			UKismetSystemLibrary::RaiseScriptError("Warning: Graph instance was spawned, but there was an error when setting graph params");
		}
	}

	FPCGGraphInstanceInfo GraphInstanceInfo;
	GraphInstanceInfo.Actor = PCGVolume;
	GraphInstanceInfo.Graph = Graph;
	return GraphInstanceInfo;
}

// Graph Instance Param --------------------------------------------------------------------------------------------
FInstancedPropertyBag UPCGEditorSubsystem::GetGraphInstanceParams(const APCGVolume* PCGVolume)
{
	using namespace PCGEditorScripting;
	if (!PCGVolume || !PCGVolume->PCGComponent || !PCGVolume->PCGComponent->GetGraphInstance())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: PCGVolume is invalid"));
		return {};
	}

	const FInstancedPropertyBag& PropertyBag = PCGVolume->PCGComponent->GetGraphInstance()->ParametersOverrides.Parameters;
	if (!PropertyBag.IsValid())
	{
		return {};
	}

	return Graph::BuildFilteredBag(PropertyBag);
}

void UPCGEditorSubsystem::SetGraphInstanceParams(const APCGVolume* PCGVolume, const FString& JsonParams)
{
	using namespace PCGEditorScripting;
	if (!PCGVolume)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: PCGVolume not found");
		return;
	}

	if (!PCGVolume->PCGComponent)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: PCGVolume has no PCG component");
		return;
	}

	UPCGGraphInstance* InOutGraphInstance = PCGVolume->PCGComponent->GetGraphInstance();
	if (!InOutGraphInstance)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: The graph instance on the PCG Volume is invalid");
		return;
	}

	if (!Graph::SetGraphInstanceParams(InOutGraphInstance, JsonParams))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Failed to set graph instance parameters"));
	}
}

void UPCGEditorSubsystem::ResetGraphInstanceParams(const APCGVolume* PCGVolume, const TArray<FName>& ParamNames)
{
	if (!PCGVolume || !PCGVolume->PCGComponent || !PCGVolume->PCGComponent->GetGraphInstance())
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: PCGVolume is invalid"));
		return;
	}

	UPCGGraphInstance* GraphInstance = PCGVolume->PCGComponent->GetGraphInstance();
	FInstancedPropertyBag& Parameters = GraphInstance->ParametersOverrides.Parameters;

	TArray<FString> NotFound;
	for (const FName& ParamName : ParamNames)
	{
		if (const FPropertyBagPropertyDesc* Param = Parameters.FindPropertyDescByName(ParamName))
		{
			GraphInstance->UpdatePropertyOverride(Param->CachedProperty, false);
		}
		else
		{
			NotFound.Add(ParamName.ToString());
		}
	}

	if (!NotFound.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("ResetGraphInstanceParams: the following parameters were not found: %s"), *FString::Join(NotFound, TEXT(", "))));
		return;
	}
	return;
}

// Node Search -----------------------------------------------------------------------------------------------------
TArray<FString> UPCGEditorSubsystem::ListNativeNodes()
{
	using namespace PCGEditorScripting;
	TArray<FString> Nodes;

	const TMap<FName, UPCGSettings*>& NodeNameToSettingsMap = Graph::GetNodeNameToSettingsMap();
	for (const auto& [Name, Settings] : NodeNameToSettingsMap)
	{
		Nodes.Add(Name.ToString());
	}

	return Nodes;
}

TArray<FString> UPCGEditorSubsystem::FindGraphPaths(const TSet<FName>& PackagePaths, TFunctionRef<bool(const FString&)> PathPredicate)
{
	return PCGEditorScripting::Graph::FindGraphPaths(PackagePaths, PathPredicate);
}

TArray<FString> UPCGEditorSubsystem::ListAvailableSubgraphs(const TArray<FName>& PackagePaths)
{
	using namespace PCGEditorScripting;
	return Graph::FindGraphPaths(TSet<FName>(PackagePaths), [](const FString& PathName)
	{
		return !PathName.Contains(TEXT("Subgraphs/"))
			&& !PathName.Contains(TEXT("Shared/"))
			&& !PathName.Contains(TEXT("_Template_"));
	});
}

// Nodes ----------------------------------------------------------------------------------------------------------
FPCGNativeNodeSchema UPCGEditorSubsystem::GetNativeNodeSchema(const FString& NodeName)
{
	using namespace PCGEditorScripting;
	if (NodeName.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError("Error: NodeName is empty");
		return {};
	}

	const TMap<FName, UPCGSettings*>& NodeNameToSettingsMap = Graph::GetNodeNameToSettingsMap();

	UPCGSettings* const* SettingsPtr = NodeNameToSettingsMap.Find(FName(NodeName));
	if (SettingsPtr == nullptr || *SettingsPtr == nullptr)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Error: NodeName %s is not in available nodes"), *NodeName));
		return {};
	}

	UPCGSettings* Settings = *SettingsPtr;
	FPCGNativeNodeSchema Result;
	Result.Name = NodeName;
	Result.Description = Settings->GetNodeTooltipText().ToString();

	TArray<FProperty*> NodeProperties = Graph::GetNodePropertiesFromSettings(Settings->GetClass());
	TArray<FPropertyBagPropertyDesc> Descs;
	for (FProperty* Property : NodeProperties)
	{
		Descs.Emplace(Property->GetFName(), Property);
	}

	FInstancedPropertyBag SchemaBag;
	SchemaBag.AddProperties(Descs);
	if (const UPropertyBag* BagStruct = SchemaBag.GetPropertyBagStruct())
	{
		Result.PropertiesSchema = UToolsetLibrary::ListStructProperties(const_cast<UPropertyBag*>(BagStruct), /*bUserVisiblePropertiesOnly=*/false);
	}

	Result.InputPins = Graph::GetNodePinsSchema(Settings->InputPinProperties());
	Result.OutputPins = Graph::GetNodePinsSchema(Settings->OutputPinProperties());
	return Result;
}

UPCGNode* UPCGEditorSubsystem::AddNode(
	UPCGGraph* Graph,
	const FString& NativeNodeType,
	const FString& NodeName,
	const FString& JsonParams,
	const FString& NodeTitle,
	const FString& NodeComment,
	const int32 XPositionIdx,
	const int32 YPositionIdx)
{
	PCGUtils::FScopedCallOutputDevice OutputDevice;
	PCGUtils::FScopedCall ScopedCall(nullptr, nullptr, OutputDevice);

	using namespace PCGEditorScripting;
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph not found");
		return nullptr;
	}

	const TMap<FName, UPCGSettings*>& AvailableNodes = Graph::GetNodeNameToSettingsMap();
	UPCGSettings* const* FoundSettings = AvailableNodes.Find(FName(NativeNodeType));

	if (!FoundSettings)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Format(TEXT("Error: Node type '{0}' does not exist"), {NativeNodeType}));
		return nullptr;
	}

	FScopedTransaction Transaction(INVTEXT("AddGraphNodeToolCall"));
	Graph->Modify();

	UPCGSettings* DefaultSettings = nullptr;
	UPCGNode* CreatedNode = Graph->AddNodeOfType((*FoundSettings)->GetClass(), DefaultSettings);
	if (!CreatedNode)
	{
		Transaction.Cancel();
		Graph::RaiseScopedErrors(ScopedCall);
		FString ErrorMessage = FString::Format(TEXT("Unable to create node with type '{0}'."), {NativeNodeType});
		UKismetSystemLibrary::RaiseScriptError(ErrorMessage);
		return nullptr;
	}

	auto OnErrorCleanup = [&]()
	{
		Graph::RaiseScopedErrors(ScopedCall);
		Transaction.Cancel();
		Graph->RemoveNode(CreatedNode);
	};

	CreatedNode->NodeTitle = FName(NodeTitle);
	CreatedNode->NodeComment = NodeComment;
	CreatedNode->bCommentBubblePinned = false;
	CreatedNode->bCommentBubbleVisible = !NodeComment.IsEmpty();

	if (!PCGEditorScripting::SafeRenameNode(CreatedNode, NodeName))
	{
		OnErrorCleanup();
		UKismetSystemLibrary::RaiseScriptError(FString::Format(TEXT("Could not name node to '{0}' (name may already be in use)"), {NodeName}));
		return nullptr;
	}

	if (!JsonParams.IsEmpty())
	{
		if (!UToolsetLibrary::SetObjectProperties(CreatedNode->GetSettings(), JsonParams, ESetObjectPropertiesFlags::BypassContainerCheck))
		{
			OnErrorCleanup();
			UKismetSystemLibrary::RaiseScriptError(TEXT("Failed to set graph params. Node not added."));
			return nullptr;
		}
	}

	CreatedNode->SetNodePosition(XPositionIdx, YPositionIdx);

	[[maybe_unused]] bool bDummy = Graph->MarkPackageDirty();
	Graph->ForceNotificationForEditor(EPCGChangeType::ExternalModification);

	return CreatedNode;
}

UPCGNode* UPCGEditorSubsystem::AddSubgraphNode(
	UPCGGraph* Graph,
	UPCGGraph* SubGraphForNode,
	const FString& NodeName,
	const FString& JsonParams,
	const FString& NodeTitle,
	const FString& NodeComment,
	const int32 XPositionIdx,
	const int32 YPositionIdx)
{
	using namespace PCGEditorScripting;

	PCGUtils::FScopedCallOutputDevice OutputDevice;
	PCGUtils::FScopedCall ScopedCall(nullptr, nullptr, OutputDevice);

	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph not found");
		return nullptr;
	}

	if (!SubGraphForNode)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: No PCGGraph asset for subgraph");
		return nullptr;
	}

	FScopedTransaction Transaction(INVTEXT("AddGraphNodeToolCall"));
	Graph->Modify();

	UPCGSubgraphSettings* SubgraphSettings = nullptr;
	UPCGNode* CreatedNode = Graph->AddNodeOfType(SubgraphSettings);
	if (!CreatedNode)
	{
		Graph::RaiseScopedErrors(ScopedCall);
		Transaction.Cancel();
		UKismetSystemLibrary::RaiseScriptError(TEXT("Unable to create subgraph node."));
		return nullptr;
	}

	auto OnErrorCleanup = [&]()
	{
		Graph::RaiseScopedErrors(ScopedCall);
		Transaction.Cancel();
		Graph->RemoveNode(CreatedNode);
	};

	CreatedNode->NodeTitle = FName(NodeTitle);
	CreatedNode->NodeComment = NodeComment;
	CreatedNode->bCommentBubblePinned = false;
	CreatedNode->bCommentBubbleVisible = !NodeComment.IsEmpty();

	if (!PCGEditorScripting::SafeRenameNode(CreatedNode, NodeName))
	{
		OnErrorCleanup();
		UKismetSystemLibrary::RaiseScriptError(FString::Format(TEXT("Could not name node to '{0}' (name may already be in use)"), {NodeName}));
		return nullptr;
	}

	SubgraphSettings->SetSubgraph(SubGraphForNode);

	UPCGGraphInterface* SubgraphInterface = SubgraphSettings->GetSubgraphInterface();
	if (!ensure(SubgraphInterface && SubgraphInterface->IsInstance()))
	{
		OnErrorCleanup();
		UKismetSystemLibrary::RaiseScriptError(TEXT("Subgraph failed to be instantiated"));
		return nullptr;
	}

	if (!JsonParams.IsEmpty())
	{
		UPCGGraphInstance* SubgraphInstance = Cast<UPCGGraphInstance>(SubgraphInterface);
		if (!Graph::SetGraphInstanceParams(SubgraphInstance, JsonParams))
		{
			OnErrorCleanup();
			UKismetSystemLibrary::RaiseScriptError(TEXT("Failed to set graph params. Node not added."));
			return nullptr;
		}
	}

	CreatedNode->SetNodePosition(XPositionIdx, YPositionIdx);

	[[maybe_unused]] bool bDummy = Graph->MarkPackageDirty();
	Graph->ForceNotificationForEditor(EPCGChangeType::ExternalModification);

	return CreatedNode;
}

void UPCGEditorSubsystem::UpdateNode(UPCGNode* Node, const FString& JsonParams, const FString& NodeTitle)
{
	using namespace PCGEditorScripting;

	PCGUtils::FScopedCallOutputDevice OutputDevice;
	PCGUtils::FScopedCall ScopedCall(nullptr, nullptr, OutputDevice);

	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Node not found");
		return;
	}

	if (!Node->GetSettings())
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Node does not have valid settings");
		return;
	}

	FScopedTransaction Transaction(INVTEXT("EditGraphNodeToolCall"));
	Node->Modify();

	if (!NodeTitle.IsEmpty())
	{
		Node->NodeTitle = FName(NodeTitle);
	}

	bool bSuccess = true;
	if (!JsonParams.IsEmpty())
	{
		if (UPCGSubgraphSettings* SubgraphSettings = Cast<UPCGSubgraphSettings>(Node->GetSettings()))
		{
			UPCGGraphInterface* SubgraphInterface = SubgraphSettings->GetSubgraphInterface();
			if (!ensure(SubgraphInterface && SubgraphInterface->IsInstance()))
			{
				Transaction.Cancel();
				Graph::RaiseScopedErrors(ScopedCall);
				UKismetSystemLibrary::RaiseScriptError(FString::Format(TEXT("Subgraph must be instantiated: {0}"), {Node->GetName()}));
				return;
			}

			UPCGGraphInstance* SubgraphInstance = Cast<UPCGGraphInstance>(SubgraphInterface);
			SubgraphInstance->Modify();

			// @todo_pcg: params not being set properly should return success: true but with warnings
			if (!Graph::SetGraphInstanceParams(SubgraphInstance, JsonParams))
			{
				Graph::RaiseScopedErrors(ScopedCall);
				Transaction.Cancel();
				UKismetSystemLibrary::RaiseScriptError(FString::Format(TEXT("Could not set params on node '{0}'."), {Node->GetName()}));
				return;
			}
		}
		else if (!UToolsetLibrary::SetObjectProperties(Node->GetSettings(), JsonParams, ESetObjectPropertiesFlags::BypassContainerCheck))
		{
			Graph::RaiseScopedErrors(ScopedCall);
			Transaction.Cancel();
			UKismetSystemLibrary::RaiseScriptError(FString::Format(TEXT("Could not set params on node '{0}'."), {Node->GetName()}));
			return;
		}
	}

	if (UPCGGraph* Graph = Node->GetGraph())
	{
		[[maybe_unused]] bool bDummy = Graph->MarkPackageDirty();
		Graph->ForceNotificationForEditor(EPCGChangeType::ExternalModification);
	}
	if (!bSuccess)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("UpdateNode failed"));
	}
}

void UPCGEditorSubsystem::SetNodeComment(UPCGNode* Node, const FString& NodeComment)
{
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Node not found");
		return;
	}

	const bool bBubbleVisible = !NodeComment.IsEmpty();

	if (Node->NodeComment == NodeComment && bBubbleVisible == Node->bCommentBubbleVisible)
	{
		// No changes
		return;
	}

	FScopedTransaction Transaction(INVTEXT("SetNodeComment"));
	Node->Modify();
	Node->NodeComment = NodeComment;
	Node->bCommentBubbleVisible = bBubbleVisible;

	if (UPCGGraph* Graph = Node->GetGraph())
	{
		[[maybe_unused]] bool bDummy = Graph->MarkPackageDirty();
		Graph->ForceNotificationForEditor(EPCGChangeType::ExternalModification);
	}

	return;
}

FPCGNodeInfo UPCGEditorSubsystem::GetNodeInfo(const UPCGNode* Node)
{
	using namespace PCGEditorScripting;
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Node not found");
		return {};
	}

	return Graph::GetNodeInfo(Node);
}

void UPCGEditorSubsystem::RepositionNode(UPCGNode* Node, const int32 XPositionIdx, const int32 YPositionIdx)
{
	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Node not found");
		return;
	}

	Node->SetNodePosition(XPositionIdx, YPositionIdx);
	return;
}

void UPCGEditorSubsystem::RemoveNode(UPCGGraph* Graph, UPCGNode* Node)
{
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph not found");
		return;
	}

	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Node not found");
		return;
	}

	// Check that the node belongs to the graph.
	if (Node->GetGraph() != Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Node should belong to the Graph");
		return;
	}

	FScopedTransaction Transaction(INVTEXT("RemoveGraphNodeToolCall"));
	Graph->RemoveNode(Node);
	Graph->ForceNotificationForEditor(EPCGChangeType::ExternalModification);
	return;
}

bool UPCGEditorSubsystem::ValidateEdge(const UPCGNode* From, const FName& FromPinLabel, const UPCGNode* To, const FName& ToPinLabel) const
{
	const UPCGGraph* Graph = From ? From->GetGraph() : nullptr;
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("The source node must belong to a PCG graph."));
		return false;
	}

	FText Reason;
	const EPCGGraphConnectionResult Result = Graph->ValidateEdge(From, FromPinLabel, To, ToPinLabel, Reason);
	if (Result == EPCGGraphConnectionResult::InvalidNode || Result == EPCGGraphConnectionResult::InvalidPin)
	{
		UKismetSystemLibrary::RaiseScriptError(Reason.ToString());
		return false;
	}

	return Result == EPCGGraphConnectionResult::Success;
}

bool UPCGEditorSubsystem::TryAddEdge(UPCGNode* From, const FName& FromPinLabel, UPCGNode* To, const FName& ToPinLabel)
{
	UPCGGraph* Graph = From ? From->GetGraph() : nullptr;
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("The source node must belong to a PCG graph."));
		return false;
	}

	FScopedTransaction Transaction(INVTEXT("Add PCG Graph Edge"));
	FText Reason;
	if (Graph->TryAddEdge(From, FromPinLabel, To, ToPinLabel, Reason) != EPCGGraphConnectionResult::Success)
	{
		Transaction.Cancel();
		UKismetSystemLibrary::RaiseScriptError(Reason.ToString());
		return false;
	}

	Graph->ForceNotificationForEditor(EPCGChangeType::ExternalModification);
	return true;
}

TArray<UPCGNode*> UPCGEditorSubsystem::ConnectNodePins(UPCGNode* FromNode, const FString& FromPinLabel, UPCGNode* ToNode, const FString& ToPinLabel)
{
	using namespace PCGEditorScripting;
	if (!FromNode)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: FromNode not found");
		return {};
	}

	if (!ToNode)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: ToNode not found");
		return {};
	}

	if (ToNode->GetGraph() != FromNode->GetGraph())
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Both nodes should belong to the same graph");
		return {};
	}

	UPCGGraph* Graph = FromNode->GetGraph();
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Target graph is invalid");
		return {};
	}

	// Check pin name validity
	UPCGPin* OutPin = FromNode->GetOutputPin(FName(FromPinLabel));
	if (!OutPin)
	{
		FString ErrorMessage = FString::Format(TEXT("[Add Graph Edge] From node '{0}' does not have an output pin named '{1}' within graph '{2}'"), {FromNode->GetName(), FromPinLabel, Graph->GetName()});
		UKismetSystemLibrary::RaiseScriptError(ErrorMessage);
		return {};
	}

	UPCGPin* InPin = ToNode->GetInputPin(FName(ToPinLabel));
	if (!InPin)
	{
		FString ErrorMessage = FString::Format(TEXT("[Add Graph Edge] To node '{0}' does not have an input pin named '{1}' within graph '{2}'"), {ToNode->GetName(), ToPinLabel, Graph->GetName()});
		UKismetSystemLibrary::RaiseScriptError(ErrorMessage);
		return {};
	}

	FScopedTransaction Transaction(INVTEXT("ConnectNodePinsToolCall"));
	Graph->Modify();

	FText Reason;
	const EPCGGraphConnectionResult Compatibility = Graph->TryAddEdge(FromNode, FName(FromPinLabel), ToNode, FName(ToPinLabel), Reason);
	TArray<UPCGNode*> AddedNodes;

	switch (Compatibility)
	{
		case EPCGGraphConnectionResult::RequiresFilter:
		{
			UPCGNode* ConversionPCGNode = FPCGSubgraphHelpers::SpawnNodeAndConnect(Graph, OutPin, InPin, UPCGFilterByTypeSettings::StaticClass(),
				[InPin](UPCGSettings* NodeSettings)
				{
					UPCGFilterByTypeSettings* Settings = CastChecked<UPCGFilterByTypeSettings>(NodeSettings);
					Settings->TargetType = InPin->Properties.AllowedTypes;
					return true;
				});

			if (!ConversionPCGNode)
			{
				Transaction.Cancel();
				UKismetSystemLibrary::RaiseScriptError(FString::Format(
					TEXT("[Add Graph Edge] Output pin '{0}' on node '{1}' is incompatible with input pin '{2}' on node '{3}' within graph '{4}' And filter node failed to be added."),
					{FromPinLabel, FromNode->GetName(), ToPinLabel, ToNode->GetName(), Graph->GetName()}));
				return {};
			}

			AddedNodes.Add(ConversionPCGNode);
			break;
		}

		case EPCGGraphConnectionResult::RequiresConversion:
		{
			TOptional<TArray<UPCGNode*>> Nodes = PCGEditorScripting::TryAddConversionNodes(Graph, OutPin, InPin);
			if (!Nodes)
			{
				Transaction.Cancel();
				UKismetSystemLibrary::RaiseScriptError(FString::Format(
					TEXT("[Add Graph Edge] Output pin '{0}' on node '{1}' is incompatible with input pin '{2}' on node '{3}' within graph '{4}' And conversion node failed to be added."),
					{FromPinLabel, FromNode->GetName(), ToPinLabel, ToNode->GetName(), Graph->GetName()}));
				return {};
			}

			AddedNodes = MoveTemp(*Nodes);
			break;
		}

		case EPCGGraphConnectionResult::Success:
			break;

		default:
			Transaction.Cancel();
			UKismetSystemLibrary::RaiseScriptError(Reason.ToString());
			return {};
	}

	Graph->ForceNotificationForEditor(EPCGChangeType::ExternalModification);
	return AddedNodes;
}

void UPCGEditorSubsystem::DisconnectNodePins(UPCGNode* FromNode, const FString& FromPinLabel, UPCGNode* ToNode, const FString& ToPinLabel)
{
	if (!FromNode)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: FromNode not found");
		return;
	}

	if (!ToNode)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: ToNode not found");
		return;
	}

	if (ToNode->GetGraph() != FromNode->GetGraph())
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Both nodes should belong to the same graph");
		return;
	}

	UPCGGraph* Graph = FromNode->GetGraph();
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Target graph is invalid");
		return;
	}

	// Check pin name validity
	UPCGPin* OutPin = FromNode->GetOutputPin(FName(FromPinLabel));
	if (!OutPin)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Format(
			TEXT("[Disconnect Node Pins] From node '{0}' does not have an output pin named '{1}' within graph '{2}'"),
			{ FromNode->GetName(), FromPinLabel, Graph->GetName() }));
		return;
	}

	UPCGPin* InPin = ToNode->GetInputPin(FName(ToPinLabel));
	if (!InPin)
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Format(
			TEXT("[Disconnect Node Pins] To node '{0}' does not have an input pin named '{1}' within graph '{2}'"),
			{ ToNode->GetName(), ToPinLabel, Graph->GetName() }));
		return;
	}

	FScopedTransaction Transaction(INVTEXT("DisconnectNodePinsToolCall"));
	Graph->Modify();
	if (!Graph->RemoveEdge(FromNode, FName(FromPinLabel), ToNode, FName(ToPinLabel)))
	{
		Transaction.Cancel();
		UKismetSystemLibrary::RaiseScriptError(FString::Format(
			TEXT("Unable to remove edge '{0}' on node '{1}' to edge '{2}' on node '{3}' in graph '{4}'"),
			{ *FromPinLabel, *FromNode->GetName(), *ToPinLabel, *ToNode->GetName(), *Graph->GetName() }));
		return;
	}

	return;
}

FString UPCGEditorSubsystem::GetExecutionSources(UObject* ExecutionSource)
{
	using namespace PCGEditorScripting;

	const IPCGGraphExecutionSource* Source = Cast<IPCGGraphExecutionSource>(ExecutionSource);
	if (ExecutionSource && !Source)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: ExecutionSource must implement PCGGraphExecutionSource"));
		return {};
	}

	const IPCGGraphExecutionSource* OriginalSource = Source ? Source->GetExecutionState().GetOriginalSource() : nullptr;
	if (Source && !OriginalSource)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: ExecutionSource has no original source"));
		return {};
	}

	TArray<TSharedPtr<FJsonValue>> Sources;
	for (const FPCGGraphExecutionSourceDescriptor& Descriptor : FPCGModule::GetConstGraphExecutionRegistry().GatherExecutionSources())
	{
		IPCGGraphExecutionSource* Candidate = Descriptor.ExecutionSource;
		const IPCGGraphExecutionSource* CandidateOriginal = Candidate ? Candidate->GetExecutionState().GetOriginalSource() : nullptr;
		if (!CandidateOriginal)
		{
			continue;
		}

		if (OriginalSource && (CandidateOriginal->GetExecutionState().GetWorld() != OriginalSource->GetExecutionState().GetWorld()
			|| CandidateOriginal->GetExecutionState().GetGraphInstance() != OriginalSource->GetExecutionState().GetGraphInstance()))
		{
			continue;
		}

		TSharedRef<FJsonObject> Entry = MakeShared<FJsonObject>();
		Entry->SetStringField(TEXT("executionSource"), GetPathNameSafe(Cast<UObject>(Candidate)));
		Entry->SetNumberField(TEXT("gridSize"), Candidate->GetExecutionState().GetGenerationGridSize());
		Entry->SetStringField(TEXT("gridCoordinates"), Candidate->GetExecutionState().GetGenerationGridCoords().ToString());
		Sources.Add(MakeShared<FJsonValueObject>(Entry));
	}

	return Json::ToJsonString(Sources);
}

UPCGDataAsset* UPCGEditorSubsystem::SaveDataAsAsset(const FPCGDataCollection& Data, const FPCGAssetExporterParameters& Parameters)
{
	if (!IsInGameThread())
	{
		UKismetSystemLibrary::RaiseScriptError("SaveDataAsAsset must be called on the game thread.");
		return nullptr;
	}

	if (Data.TaggedData.IsEmpty())
	{
		return nullptr;
	}

	FPCGAssetExporterParameters ExportParameters = Parameters;
	if (IsRunningCommandlet() || FApp::IsUnattended() || GIsRunningUnattendedScript || !FApp::CanEverRender())
	{
		ExportParameters.bOpenSaveDialog = false;
	}

	const TStrongObjectPtr<UPCGDataCollectionExporter> Exporter(NewObject<UPCGDataCollectionExporter>());
	Exporter->Data = Data;

	// The exporter only duplicates transient data into the destination asset.
	for (FPCGTaggedData& TaggedData : Exporter->Data.TaggedData)
	{
		if (TaggedData.Data && TaggedData.Data->GetOuter() != GetTransientPackage())
		{
			TaggedData.Data = TaggedData.Data->DuplicateData(nullptr);
		}
	}

	UPackage* Package = UPCGAssetExporterUtils::CreateAsset(
		Exporter->GetAssetType(),
		ExportParameters,
		[&Exporter](const FString& PackagePath, UObject* Object)
		{
			UPCGDataAsset* Asset = CastChecked<UPCGDataAsset>(Object);
			if (!Exporter->ShouldSave(Asset))
			{
				// Unchanged data still needs to honor the requested disk save.
				return true;
			}

			return Exporter->Export(PackagePath, Asset);
		},
		nullptr);

	return Package ? Cast<UPCGDataAsset>(Package->FindAssetInPackage()) : nullptr;
}

FString UPCGEditorSubsystem::GetNodeDataView(
	UObject* ExecutionSource,
	const UPCGNode* Node,
	const FString& PinLabel,
	const FString& AttributeName,
	const int32 StartIndex,
	const int32 EndIndex,
	const FString& ExecutionStack)
{
	using namespace PCGEditorScripting;

	if (!Node)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: No Node found at that path");
		return {};
	}

	IPCGGraphExecutionSource* Source = Cast<IPCGGraphExecutionSource>(ExecutionSource);
	if (!Source)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: ExecutionSource must implement PCGGraphExecutionSource");
		return {};
	}

	if (UPCGComponent* Component = Cast<UPCGComponent>(Source))
	{
		const UPCGSubsystem* Subsystem = Cast<UPCGSubsystem>(Component->GetExecutionState().GetSubsystem());
		const FPCGRuntimeGenScheduler* Scheduler = Subsystem ? Subsystem->GetRuntimeGenScheduler() : nullptr;
		if (UPCGRuntimeGenExecutionSource* RuntimeSource = Scheduler ? Scheduler->GetOriginalRuntimeGenExecutionSource(Component) : nullptr)
		{
			Source = RuntimeSource;
		}
	}

	const auto MakeStatus = [Source](const FString& Status, const FString& Reason)
	{
		TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		Result->SetStringField(TEXT("status"), Status);
		Result->SetStringField(TEXT("reason"), Reason);
		Result->SetStringField(TEXT("executionSource"), GetPathNameSafe(Cast<UObject>(Source)));
		return Result;
	};

	IPCGGraphExecutionState& ExecutionState = Source->GetExecutionState();
	const UPCGGraph* Graph = ExecutionState.GetGraph();
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: No graph found on the execution source");
		return {};
	}

	const bool bIsInputNode = (Node == Graph->GetInputNode());
	const bool bIsOutputNode = (Node == Graph->GetOutputNode());
	const bool bIsInputOutputNode = bIsInputNode || bIsOutputNode;
	bool bFoundInGraph = false;
	if (!bIsInputOutputNode)
	{
		Graph->ForEachNodeRecursively([Node, &bFoundInGraph](UPCGNode* GraphNode)
		{
			if (GraphNode == Node)
			{
				bFoundInGraph = true;
				return false;
			}

			return true;
		});
	}

	if (!bIsInputOutputNode && !bFoundInGraph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Node does not belong to this graph instance");
		return {};
	}

	if (StartIndex < 0 || EndIndex < -1 || (EndIndex != -1 && EndIndex < StartIndex))
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: Use 0 <= StartIndex <= EndIndex, or EndIndex = -1 for all remaining elements."));
		return {};
	}

	// Validate the requested output pin exists on the node
	const UPCGPin* OutputPin = Node->GetOutputPin(FName(PinLabel));
	if (!OutputPin)
	{
		FString AvailablePins = FString::JoinBy(Node->GetOutputPins(), TEXT(", "), [](const UPCGPin* Pin) { return Pin->Properties.Label.ToString(); });

		FString ErrorMessage = FString::Printf(
			TEXT("Error: Node '%s' has no output pin '%s'. Available: %s"),
			*Node->GetFName().ToString(),
			*PinLabel, *AvailablePins);
		UKismetSystemLibrary::RaiseScriptError(ErrorMessage);
		return {};
	}

	// Do not change capture requirements midway through an execution that was compiled without them.
	if (ExecutionState.IsGenerating() || ExecutionState.IsRefreshInProgress())
	{
		return Json::ToJsonString(MakeStatus(TEXT("pending"), TEXT("execution")));
	}

	UPCGSettings* Settings = Node->GetSettings();
	if (!Settings)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: Node has no settings"));
		return {};
	}

	FPCGGraphExecutionInspection& Inspection = ExecutionState.GetInspection();
	const bool bEnableSourceInspection = !Inspection.IsInspecting();
	const bool bWasNodeInspecting = Settings->bIsInspecting;
	const bool bEnableGPUInspection = Settings->ShouldExecuteOnGPU() && !bWasNodeInspecting;
	if (bEnableSourceInspection)
	{
		Inspection.EnableInspection();
	}

	Settings->bIsInspecting = true;
	if (bEnableSourceInspection || bEnableGPUInspection)
	{
		const auto RestoreInspectionState = [&Inspection, Settings, bEnableSourceInspection, bWasNodeInspecting]()
		{
			if (bEnableSourceInspection)
			{
				Inspection.DisableInspection();
			}

			Settings->bIsInspecting = bWasNodeInspecting;
		};

		// Match the graph editor's inspection refresh, preserving runtime scheduling and local sources.
		if (ExecutionState.IsManagedByRuntimeGenSystem())
		{
			UPCGSubsystem* Subsystem = Cast<UPCGSubsystem>(ExecutionState.GetSubsystem());
			if (!Subsystem)
			{
				RestoreInspectionState();
				UKismetSystemLibrary::RaiseScriptError(TEXT("Error: Runtime execution source has no PCG world subsystem"));
				return {};
			}

			Subsystem->RefreshRuntimeGenExecutionSource(Source, EPCGChangeType::Node);

			const FPCGRuntimeGenScheduler* Scheduler = Subsystem->GetRuntimeGenScheduler();
			if (Scheduler && Scheduler->IsGenerationPaused())
			{
				return Json::ToJsonString(MakeStatus(TEXT("unavailable"), TEXT("Runtime generation is paused.")));
			}
		}
		else
		{
			IPCGGraphExecutionState::FGenerateParams GenerateParams;
			GenerateParams.bEvenIfAlreadyGenerated = true;
			GenerateParams.bGenerateLocalSources = false;
			if (ExecutionState.Generate(GenerateParams) == InvalidPCGTaskId)
			{
				RestoreInspectionState();
				UKismetSystemLibrary::RaiseScriptError(TEXT("Error: Execution source could not schedule generation for inspection"));
				return {};
			}
		}

		return Json::ToJsonString(MakeStatus(TEXT("pending"), TEXT("capture")));
	}

	if (ExecutionState.IsManagedByRuntimeGenSystem())
	{
		const UPCGSubsystem* Subsystem = Cast<UPCGSubsystem>(ExecutionState.GetSubsystem());
		const FPCGRuntimeGenScheduler* Scheduler = Subsystem ? Subsystem->GetRuntimeGenScheduler() : nullptr;

		if (Scheduler && Scheduler->IsGenerationPaused())
		{
			return Json::ToJsonString(MakeStatus(TEXT("unavailable"), TEXT("Runtime generation is paused.")));
		}

		if (Scheduler && Scheduler->IsGenerationPending(Source))
		{
			return Json::ToJsonString(MakeStatus(TEXT("pending"), TEXT("capture")));
		}

		if (!ExecutionState.IsGenerated())
		{
			return Json::ToJsonString(MakeStatus(TEXT("unavailable"), TEXT("Runtime capture is unavailable. Generation may be paused, disabled or not queued. Check generation range and scheduling policy.")));
		}
	}

	using FNodeExecData = FPCGGraphExecutionInspection::FNodeExecutedNotificationData;

	const TSet<FNodeExecData> NodeStacks = Inspection.GetExecutedNodeStacks(Node);

	if (NodeStacks.IsEmpty())
	{
		return Json::ToJsonString(MakeStatus(TEXT("unavailable"), TEXT("No captured execution for this node. Check execution, branching and source selection.")));
	}

	TArray<TSharedPtr<FJsonValue>> StackPaths;
	const FNodeExecData* SelectedStack = nullptr;
	for (const FNodeExecData& NodeStack : NodeStacks)
	{
		FString StackPath;
		NodeStack.Stack.CreateStackFramePath(StackPath);
		StackPaths.Add(MakeShared<FJsonValueString>(StackPath));
		if (ExecutionStack == StackPath || (ExecutionStack.IsEmpty() && NodeStacks.Num() == 1))
		{
			SelectedStack = &NodeStack;
		}
	}

	if (!SelectedStack && ExecutionStack.IsEmpty())
	{
		TSharedRef<FJsonObject> Result = MakeStatus(TEXT("selection_required"), TEXT("Select ExecutionStack for the desired node invocation."));
		Result->SetArrayField(TEXT("executionStacks"), StackPaths);
		return Json::ToJsonString(Result);
	}

	if (!SelectedStack)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("Error: ExecutionStack is not present in the captured execution. Query without it to list current stacks."));
		return {};
	}

	FPCGStack QueryStack = SelectedStack->Stack;
	TArray<FPCGStackFrame>& StackFrames = QueryStack.GetStackFramesMutable();
	StackFrames.Reserve(StackFrames.Num() + 2);
	StackFrames.Emplace(Node);
	StackFrames.Emplace(OutputPin);

	TSharedPtr<FPCGInspectionData> InspectionData = Inspection.GetInspectionDataPtr(QueryStack);
	if (!InspectionData || !InspectionData->Data)
	{
		return Json::ToJsonString(MakeStatus(TEXT("unavailable"),
			TEXT("No inspection-cache entry for this pin. This does not establish that the output was empty.")));
	}

	const FPCGDataCollection& DataCollection = *InspectionData->Data;
	if (DataCollection.TaggedData.IsEmpty())
	{
		return TEXT("[]");
	}

	TArray<const UPCGData*> ReadbackData;
	const bool bRenderingAvailable = FApp::CanEverRender();
	const auto MakeRenderingUnavailable = [&MakeStatus]()
	{
		return Json::ToJsonString(MakeStatus(TEXT("unavailable"), TEXT("GPU proxy or unread texture inspection is unavailable because rendering is unavailable.")));
	};

	bool bReadbacksComplete = true;
	for (const FPCGTaggedData& TaggedData : DataCollection.TaggedData)
	{
		const UPCGData* Data = TaggedData.Data.Get();
		if (const UPCGProxyForGPUData* Proxy = Cast<UPCGProxyForGPUData>(Data))
		{
			if (!bRenderingAvailable)
			{
				return MakeRenderingUnavailable();
			}

			const UPCGProxyForGPUData::FReadbackResult Readback = Proxy->GetCPUData(nullptr);
			bReadbacksComplete &= Readback.bComplete;
			Data = Readback.TaggedData.Data;
			if (Readback.bComplete && !Data)
			{
				UKismetSystemLibrary::RaiseScriptError(TEXT("Error: GPU readback completed without CPU data"));
				return {};
			}
		}
		else if (const UPCGTexture2DBaseData* TextureData = Cast<UPCGTexture2DBaseData>(Data))
		{
			if (!bRenderingAvailable && !TextureData->IsReadbackComplete())
			{
				return MakeRenderingUnavailable();
			}

			bReadbacksComplete &= TextureData->RequestCPUReadback();
		}

		ReadbackData.Add(Data);
	}

	if (!bReadbacksComplete)
	{
		return Json::ToJsonString(MakeStatus(TEXT("pending"), TEXT("readback")));
	}

	// Serialize each data item with UPCGDataViewJsonConverter
	FInstancedStruct Params;
	Params.InitializeAs<FPCGDataViewJsonParameters>();
	FPCGDataViewJsonParameters& JsonParams = Params.GetMutable<FPCGDataViewJsonParameters>();
	JsonParams.AttributeLayout = EPCGDataViewAttributeLayout::ByElement;
	JsonParams.bPrettyJson = false;
	JsonParams.bUseElementRange = (StartIndex != 0 || EndIndex != -1);
	JsonParams.StartIndex = StartIndex;

	const UPCGDataViewJsonConverter* Converter = GetDefault<UPCGDataViewJsonConverter>();

	TArray<FString> SerializedItems;
	for (const UPCGData* Data : ReadbackData)
	{
		if (!Data)
		{
			continue;
		}

		FPCGDataView DataView;
		if (const UPCGDataViewData* DataViewData = Cast<UPCGDataViewData>(Data))
		{
			DataView = DataViewData->GetDataView();
		}
		else
		{
			DataView.ViewedData = Data;
		}

		// Configure selection based on AttributeName
		if (AttributeName.IsEmpty())
		{
			DataView.Selection.bAllAttributes = true;
		}
		else // Set the attribute explicitly
		{
			DataView.Selection.bAllAttributes = false;
			DataView.Selection.Attributes.Reset();
			DataView.Selection.Attributes.Add(FPCGAttributePropertySelector::CreateSelectorFromString<FPCGAttributePropertySelector>(AttributeName));
		}

		if (JsonParams.bUseElementRange)
		{
			const int32 NumElements = PCGHelpers::GetNumberOfElements(DataView.ViewedData);
			if (StartIndex > NumElements)
			{
				UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("Error: StartIndex (%d) out of bounds. Data has %d elements."), StartIndex, NumElements));
				return {};
			}

			JsonParams.EndIndex = (EndIndex == -1) ? NumElements : EndIndex;
		}

		// Serialize to JSON string
		TValueOrError<FString, FText> JsonResult = Converter->SerializeToString(DataView, Params);
		if (JsonResult.HasError())
		{
			UKismetSystemLibrary::RaiseScriptError(JsonResult.GetError().ToString());
			return {};
		}

		SerializedItems.Add(JsonResult.StealValue());
	}

	if (SerializedItems.IsEmpty())
	{
		FString ErrorMessage = FString::Printf(TEXT("Node '%s' was executed but had no qualified data on pin '%s'."), *Node->GetFName().ToString(), *PinLabel);
		UKismetSystemLibrary::RaiseScriptError(ErrorMessage);
		return {};
	}

	// Return single or by array
	if (SerializedItems.Num() == 1)
	{
		return SerializedItems[0];
	}

	return FString::Printf(TEXT("[%s]"), *FString::Join(SerializedItems, TEXT(",")));
}

// Comment Boxes ---------------------------------------------------------------------------------------------------
FString UPCGEditorSubsystem::AddCommentBox(UPCGGraph* Graph, const TArray<UPCGNode*>& Nodes, const FString& Comment, FLinearColor Color)
{
	using namespace PCGEditorScripting;
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph not found");
		return {};
	}

	if (Nodes.IsEmpty())
	{
		UKismetSystemLibrary::RaiseScriptError("Error: No nodes to put in comment box");
		return {};
	}

	if (Algo::AnyOf(Nodes, [](const UPCGNode* Node){ return Node == nullptr; }))
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Nodes cannot contain null object.");
		return {};
	}

	// Check that the nodes belong to the graph.
	if (!Algo::AllOf(Nodes, [Graph](UPCGNode* Node) { return Node->GetGraph() == Graph; }))
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Nodes should all belong to the Graph");
		return {};
	}

	FIntRect CommentBox = PCGEditorScripting::GetNodesBoundBox(Nodes);

	TArray<FPCGGraphCommentNodeData> CommentNodes = Graph->GetCommentNodes();
	FPCGGraphCommentNodeData& CommentAdded = CommentNodes.Emplace_GetRef(
		CommentBox.Min.X,
		CommentBox.Min.Y,
		CommentBox.Width(),
		CommentBox.Height(),
		Comment, 
		Color);
	CommentAdded.GUID = FGuid::NewGuid();

	FScopedTransaction Transaction(INVTEXT("AddCommentBoxToolCall"));
	Graph->Modify();
	Graph->SetCommentNodes(CommentNodes);
	[[maybe_unused]] bool bDummy = Graph->MarkPackageDirty();
	Graph->ForceNotificationForEditor(EPCGChangeType::ExternalModification);

	return CommentAdded.GUID.ToString();
}

void UPCGEditorSubsystem::UpdateCommentBox(UPCGGraph* Graph, const FString& CommentId, const TArray<UPCGNode*>& Nodes, const FString& Comment,
                                        FLinearColor Color)
{
	using namespace PCGEditorScripting;
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph not found");
		return;
	}

	TArray<FPCGGraphCommentNodeData> CommentNodes = Graph->GetCommentNodes();
	FPCGGraphCommentNodeData* FoundComment = CommentNodes.FindByPredicate([&CommentId](const FPCGGraphCommentNodeData& Comment)
	{
		return Comment.GUID.ToString() == CommentId;
	});

	if (!FoundComment)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: No Comment with the given id.");
		return;
	}

	if (!Nodes.IsEmpty())
	{
		if (Algo::AnyOf(Nodes, [](const UPCGNode* Node) { return Node == nullptr; }))
		{
			UKismetSystemLibrary::RaiseScriptError("Error: Nodes cannot contain null object.");
			return;
		}

		// Check that the nodes belong to the graph.
		if (!Algo::AllOf(Nodes, [Graph](UPCGNode* Node) { return Node->GetGraph() == Graph; }))
		{
			UKismetSystemLibrary::RaiseScriptError("Error: Nodes should all belong to the Graph");
			return;
		}

		const FIntRect CommentBox = PCGEditorScripting::GetNodesBoundBox(Nodes);

		FoundComment->NodePosX = CommentBox.Min.X;
		FoundComment->NodePosY = CommentBox.Min.Y;
		FoundComment->NodeWidth = CommentBox.Width();
		FoundComment->NodeHeight = CommentBox.Height();
	}

	FoundComment->CommentColor = Color;
	if (!Comment.IsEmpty())
	{
		FoundComment->NodeComment = Comment;
	}

	FScopedTransaction Transaction(INVTEXT("UpdateCommentBoxToolCall"));
	Graph->Modify();
	Graph->SetCommentNodes(CommentNodes);
	[[maybe_unused]] bool bDummy = Graph->MarkPackageDirty();
	Graph->ForceNotificationForEditor(EPCGChangeType::ExternalModification);
	return;
}

void UPCGEditorSubsystem::RemoveCommentBox(UPCGGraph* Graph, const FString& CommentId)
{
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: Graph not found");
		return;
	}

	TArray<FPCGGraphCommentNodeData> CommentNodes = Graph->GetCommentNodes();
	const int32 NbRemoved = CommentNodes.RemoveAll([&CommentId](const FPCGGraphCommentNodeData& Comment)
	{
		return Comment.GUID.ToString() == CommentId;
	});

	if (NbRemoved == 0)
	{
		UKismetSystemLibrary::RaiseScriptError("Error: No Comment with the given id.");
		return;
	}

	FScopedTransaction Transaction(INVTEXT("RemoveCommentBoxToolCall"));
	Graph->Modify();
	Graph->SetCommentNodes(CommentNodes);
	[[maybe_unused]] bool bDummy = Graph->MarkPackageDirty();
	Graph->ForceNotificationForEditor(EPCGChangeType::ExternalModification);
	return;
}

UObject* UPCGEditorSubsystem::ResolveToolDispatchTarget() const
{
	return GEditor ? GEditor->GetEditorSubsystem<UPCGEditorSubsystem>() : nullptr;
}

void UPCGEditorSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UToolsetRegistrySubsystem>();
	Super::Initialize(Collection);
	SelectorConverter = MakeShared<UE::PCGEditorScripting::FPCGAttributePropertySelectorConverter>();
	if (UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get())
	{
		Registry->RegisterConverter(SelectorConverter);
	}
}

void UPCGEditorSubsystem::Deinitialize()
{
	if (UE::ToolsetRegistry::FToolsetRegistry* Registry = UE::ToolsetRegistry::FToolsetRegistry::Get())
	{
		Registry->UnregisterConverter(SelectorConverter);
	}

	SelectorConverter.Reset();
	Super::Deinitialize();
}

namespace PCGEditorScriptingAsync::Private
{
	UPCGExecuteGraphInstanceAsyncResult* TrackGraphExecution(IPCGGraphExecutionSource* Source, FPCGTaskId TaskId);

	void TriggerSelectionUpdate()
	{
		if (GEditor && GEditor->GetEditorSubsystem<ULevelEditorSubsystem>())
		{
			// Since we might have been moving things around (component wise) we need to force a selection set change,
			// Which in turn will trigger a component visualizer update.
			if (UTypedElementSelectionSet* SelectionSet = GEditor->GetEditorSubsystem<ULevelEditorSubsystem>()->GetSelectionSet())
			{
				SelectionSet->OnChanged().Broadcast(SelectionSet);
			}
		}
	}
} // namespace PCGEditorScriptingAsync::Private

UPCGExecuteGraphInstanceAsyncResult* UPCGEditorSubsystem::ExecuteGraphInstance(UObject* ExecutionSource)
{
	using namespace UE::AsyncFunctionResult;

	IPCGGraphExecutionSource* Source = Cast<IPCGGraphExecutionSource>(ExecutionSource);
	if (!Source)
	{
		return MakeErrorResult<UPCGExecuteGraphInstanceAsyncResult>(TEXT("Error: ExecutionSource must implement PCGGraphExecutionSource"));
	}

	IPCGGraphExecutionState& ExecutionState = Source->GetExecutionState();
	if (ExecutionState.IsGenerating())
	{
		return MakeErrorResult<UPCGExecuteGraphInstanceAsyncResult>(TEXT("Error: Execution source is already generating."));
	}

	IPCGGraphExecutionState::FGenerateParams Params =
	{
		.bEvenIfAlreadyGenerated = true
	};

	const FPCGTaskId TaskId = ExecutionState.Generate(Params);
	return PCGEditorScriptingAsync::Private::TrackGraphExecution(Source, TaskId);
}

UPCGExecuteGraphInstanceAsyncResult* UPCGEditorSubsystem::WaitForGraphInstance(UObject* ExecutionSource)
{
	using namespace UE::AsyncFunctionResult;

	IPCGGraphExecutionSource* Source = Cast<IPCGGraphExecutionSource>(ExecutionSource);
	if (!Source)
	{
		return MakeErrorResult<UPCGExecuteGraphInstanceAsyncResult>(TEXT("Error: ExecutionSource must implement PCGGraphExecutionSource"));
	}

	IPCGGraphExecutionState& ExecutionState = Source->GetExecutionState();
	if (!ExecutionState.IsGenerating())
	{
		return MakeErrorResult<UPCGExecuteGraphInstanceAsyncResult>(TEXT("Error: Execution source is not currently generating."));
	}

	return PCGEditorScriptingAsync::Private::TrackGraphExecution(Source, ExecutionState.GetGenerationTaskId());
}

UPCGExecuteGraphInstanceAsyncResult* PCGEditorScriptingAsync::Private::TrackGraphExecution(IPCGGraphExecutionSource* Source, FPCGTaskId TaskId)
{
	using namespace UE::AsyncFunctionResult;

	if (TaskId != InvalidPCGTaskId)
	{
		if (IPCGBaseSubsystem* PCGSubsystem = Source->GetExecutionState().GetSubsystem())
		{
			// Executor teardown can discard tasks without invoking their abort callbacks.
			struct FPendingExecutionResult : public FGCObject
			{
				TObjectPtr<UPCGExecuteGraphInstanceAsyncResult> Result = NewObject<UPCGExecuteGraphInstanceAsyncResult>();

				virtual ~FPendingExecutionResult() override
				{
					if (!GExitPurge && !IsEngineExitRequested() && !Result->bIsComplete)
					{
						Result->SetError(TEXT("Graph generation was abandoned before completion."));
					}
				}

				virtual void AddReferencedObjects(FReferenceCollector& Collector) override { Collector.AddReferencedObject(Result); }

				virtual FString GetReferencerName() const override { return TEXT("PCGEditorSubsystem::FPendingExecutionResult"); }

				virtual bool GetReferencerPropertyName(UObject* Object, FString& OutPropertyName) const override
				{
					if (Object != Result)
					{
						return false;
					}

					OutPropertyName = TEXT("Result");
					return true;
				}
			};

			const TSharedRef<FPendingExecutionResult> PendingResult = MakeShared<FPendingExecutionResult>();
			FPCGScheduleGenericParams CompletionParams([WeakSource = TWeakInterfacePtr<IPCGGraphExecutionSource>(Source), PendingResult](FPCGContext*)
			{
				if (!WeakSource.IsValid())
				{
					PendingResult->Result->SetError(TEXT("Execution source was no longer valid."));
					return true;
				}

				const PCGUtils::FExtraCapture& Capture = WeakSource->GetExecutionState().GetExtraCapture();
				const TMap<TWeakObjectPtr<const UPCGNode>, TArray<PCGUtils::FCapturedMessage>>& NodeToMessageMap = Capture.GetCapturedMessages();

				TArray<FPCGNodeExecutionMessage> Messages;
				for (const TPair<TWeakObjectPtr<const UPCGNode>, TArray<PCGUtils::FCapturedMessage>>& Pair : NodeToMessageMap)
				{
					const UPCGNode* Node = Pair.Key.Get();
					if (!Node)
					{
						continue;
					}

					const FString NodeName = Node->GetFName().ToString();
					for (const PCGUtils::FCapturedMessage& CapturedMessage : Pair.Value)
					{
						FPCGNodeExecutionMessage& Entry = Messages.AddDefaulted_GetRef();
						Entry.Message = CapturedMessage.Message;
						Entry.Severity = PCGEditorScripting::Graph::VerbosityToString(CapturedMessage.Verbosity);
						Entry.ReporterNode = NodeName;
					}
				}

				PendingResult->Result->SetValue(MoveTemp(Messages));
				return true;
			}, [PendingResult](FPCGContext*)
			{
				PendingResult->Result->SetError(TEXT("Graph generation was cancelled or aborted."));
			}, Source, {TaskId});

			const FPCGTaskId CompletionTaskId = PCGSubsystem->ScheduleGeneric(CompletionParams);

			if (CompletionTaskId == InvalidPCGTaskId)
			{
				PendingResult->Result->SetError(TEXT("Failed to schedule graph generation completion tracking."));
			}

			return PendingResult->Result.Get();
		}
	}

	return MakeErrorResult<UPCGExecuteGraphInstanceAsyncResult>(TEXT("Failed to schedule or track graph generation."));
}

UAsyncFunctionResultVoid* UPCGEditorSubsystem::DrawSpline(const FString& ActorLabel, const FString& ActorTag, bool bRedraw, bool bClosedSpline)
{
	using namespace UE::AsyncFunctionResult;

	const FEditorModeID EM_PCGEditorModeId = TEXT("EM_PCGEditorMode");
	ensure(IsInGameThread());

	PCGUtils::FScopedCallOutputDevice OutputDevice;
	PCGUtils::FScopedCall ScopedCall(nullptr, nullptr, OutputDevice);

	UEditorActorSubsystem* EditorActorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UEditorActorSubsystem>() : nullptr;

	if (!GEditor || !EditorActorSubsystem)
	{
		return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("Redraw: Invalid engine state (unable to retrieve editor or editor actor subsystem)."));
	}

	if (bRedraw)
	{
		TArray<AActor*> AllActors = EditorActorSubsystem->GetAllLevelActors();
		AActor** FoundActor = AllActors.FindByPredicate([&ActorLabel](AActor* Actor) { return Actor->GetActorLabel() == ActorLabel; });
		if (!FoundActor)
		{
			return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("Redraw: Actor not found."));
		}

		EditorActorSubsystem->SetSelectedLevelActors({*FoundActor});
	}
	else
	{
		EditorActorSubsystem->SelectNothing();
	}

	IConsoleObject* EnableToolConsoleObject = IConsoleManager::Get().FindConsoleObject((TEXT("pcg.EnableTool")));
	IConsoleCommand* EnableToolCommand = EnableToolConsoleObject ? EnableToolConsoleObject->AsCommand() : nullptr;
	FString ToolName = bClosedSpline ? "SplineSurfaceTool" : "SplineTool";
	const TArray<FString> EnableToolArgs = {ToolName};

	if (EnableToolCommand)
	{
		if (IPCGEditorModule* PCGEditorModule = IPCGEditorModule::Get())
		{
			// This actually starts the sequence of events. It must be done before getting the events if we want the tool
			//   manager to be the right one for the events.
			UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext(true).World() : nullptr;
			if (!EnableToolCommand->Execute(EnableToolArgs, EditorWorld, OutputDevice))
			{
				return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("Fail to enable draw mode."));
			}

			TSharedPtr<FDelegateHandle> ToolEndedDelegateHandle = MakeShared<FDelegateHandle>();
			TSharedPtr<FDelegateHandle> ToolStartedDelegateHandle = MakeShared<FDelegateHandle>();
			FEditorModeTools& ModeTools = GLevelEditorModeTools();

			UEdMode* EditorMode = ModeTools.GetActiveScriptableMode(EM_PCGEditorModeId);
			UInteractiveToolManager* ToolManager = EditorMode ? EditorMode->GetToolManager() : nullptr;

			if (!ToolManager)
			{
				return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("Fail to enable draw mode."));
			}

			UInteractiveToolManager::FToolManagerToolStartedSignature& OnEditorModeToolStarted = ToolManager->OnToolStarted;
			UInteractiveToolManager::FToolManagerToolCancelledSignature& OnEditorModeToolEnded = ToolManager->OnToolEndedWithStatus;

			// Temporary label of the created actor to make sure we do not post-process the wrong actor. 
			FGuid NewActorGuidName = FGuid::NewGuid();
			FString TemporaryUniqueActorLabel = "TempDrawSplineActor_" + NewActorGuidName.ToString();
			
			TObjectPtr<UAsyncFunctionResultVoid> AsyncResult = NewObject<UAsyncFunctionResultVoid>();
			auto ToolEndedLambda = [
				AsyncResult = TStrongObjectPtr(AsyncResult.Get()),
				ActorLabel = ActorLabel,
				TemporaryUniqueActorLabel,
				bRedraw,
				ActorTag = ActorTag,
				ToolEndedDelegateHandle = ToolEndedDelegateHandle,
				&OnEditorModeToolEnded]
			(UInteractiveToolManager* ToolManager, UInteractiveTool* InTool, EToolShutdownType ShutdownReason)
			{
				ensure(IsInGameThread());
				if (ToolEndedDelegateHandle && ToolEndedDelegateHandle->IsValid())
				{
					OnEditorModeToolEnded.Remove(*ToolEndedDelegateHandle);
					ToolEndedDelegateHandle->Reset();
				}

				if (ShutdownReason != EToolShutdownType::Cancel)
				{
					UEditorActorSubsystem* EditorActorSubsystem = GEditor ? GEditor->GetEditorSubsystem<UEditorActorSubsystem>() : nullptr;

					TArray<AActor*> AllActors;
					if (EditorActorSubsystem)
					{
						AllActors = EditorActorSubsystem->GetAllLevelActors();
					}

					const FString& ActorLabelToSearch = bRedraw ? ActorLabel : TemporaryUniqueActorLabel;
					if (AActor** FoundActorPtr = AllActors.FindByPredicate([&ActorLabelToSearch](const AActor* Actor) { return Actor->GetActorLabel() == ActorLabelToSearch; }))
					{
						check(*FoundActorPtr);
						AActor* Actor = *FoundActorPtr;
						if (UPCGComponent* PCGComponent = Actor->FindComponentByClass<UPCGComponent>())
						{
							Actor->RemoveOwnedComponent(PCGComponent);
							PCGComponent->DestroyComponent();
						}
						
						if (!bRedraw)
						{
							Actor->SetActorLabel(ActorLabel);
						}
						
						if (!Actor->Tags.Contains(ActorTag))
						{
							Actor->Tags.Add(FName(ActorTag));
						}
						
						AsyncResult->SetCompleted();
					}
					else
					{
						const FString ErrorMessage = FString::Format(TEXT("Cannot tag new actor as it is not in the level: '{0}'."), {ActorLabelToSearch});
						AsyncResult->SetError(ErrorMessage);
					}
				}
				else
				{
					AsyncResult->SetError(TEXT("Tool mode was cancelled by the user."));
				}

				// Restore to default mode anyway at the end.
				GLevelEditorModeTools().ActivateMode(FEditorModeID("EM_Default"));

				// Trigger a selection update to make sure drawn splines are still properly visible
				PCGEditorScriptingAsync::Private::TriggerSelectionUpdate();
			};

			auto ToolStartedLambda = [
				ToolEndedLambda,
				AsyncResult = TStrongObjectPtr(AsyncResult.Get()),
				ToolEndedDelegateHandle = ToolEndedDelegateHandle,
				ToolStartedDelegateHandle = ToolStartedDelegateHandle,
				&OnEditorModeToolStarted,
				&OnEditorModeToolEnded,
				ActorLabel=TemporaryUniqueActorLabel]
			(UInteractiveToolManager* ToolManager, UInteractiveTool* InTool)
			{
				PCGUtils::FScopedCallOutputDevice OutputDevice;
				PCGUtils::FScopedCall ScopedCall(nullptr, nullptr, OutputDevice);

				ensure(IsInGameThread());
				if (ToolStartedDelegateHandle && ToolStartedDelegateHandle->IsValid())
				{
					OnEditorModeToolStarted.Remove(*ToolStartedDelegateHandle);
					ToolStartedDelegateHandle->Reset();
				}

				// Make sure the next sequence event is caught.
				*ToolEndedDelegateHandle = OnEditorModeToolEnded.AddLambda(ToolEndedLambda);

				IConsoleObject* SetToolSettingsConsoleObject = IConsoleManager::Get().FindConsoleObject((TEXT("pcg.tool.SetGraph")));

				IConsoleCommand* SetToolSettingsCommand = SetToolSettingsConsoleObject ? SetToolSettingsConsoleObject->AsCommand() : nullptr;
				const FString EmptyGraphPath{};
				const TArray<FString> SetToolSettingsArgs = {EmptyGraphPath, ActorLabel};
				UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext(true).World() : nullptr;
				if (!SetToolSettingsCommand || !SetToolSettingsCommand->Execute(SetToolSettingsArgs, EditorWorld, OutputDevice))
				{
					OnEditorModeToolEnded.Remove(*ToolEndedDelegateHandle);
					ToolEndedDelegateHandle->Reset();
					AsyncResult->SetError(TEXT("Fail to set draw tool settings."));
				}
			};
			*ToolStartedDelegateHandle = OnEditorModeToolStarted.AddLambda(ToolStartedLambda);

			return AsyncResult;
		}
		else
		{
			return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("Fail to get PCGEditorModule."));
		}
	}

	return MakeErrorResult<UAsyncFunctionResultVoid>(TEXT("Unknown error."));
}

UPCGExecuteGraphInstanceAsyncResult* UPCGEditorSubsystem::ExecuteTransientGraphAsync(UPCGGraph* Graph, const TMap<FString, FString>& Params)
{
	using namespace UE::AsyncFunctionResult;

	if (!ensure(IsInGameThread()))
	{
		return MakeErrorResult<UPCGExecuteGraphInstanceAsyncResult>(TEXT("Error: This needs to be run from the game thread."));
	}

	if (!Graph)
	{
		return MakeErrorResult<UPCGExecuteGraphInstanceAsyncResult>(TEXT("Error: Graph is null"));
	}

	UPCGSubsystem* PCGSubsystem = UPCGSubsystem::GetSubsystemForCurrentWorld();
	if (!PCGSubsystem)
	{
		return MakeErrorResult<UPCGExecuteGraphInstanceAsyncResult>(TEXT("Error: Failed to get PCGSubsystem for current world"));
	}

	// Create a transient graph instance to avoid modifying the source asset.
	// Do NOT use UPCGGraphInstance::CreateInstance here. CreateInstance hardcodes RF_Transactional |
	// RF_Public, then calls SetGraph which calls Modify(). With RF_Transactional set, Modify() saves
	// the object into the undo transaction buffer as a strong TObjectPtr reference. Each call
	// accumulates such entries; when the undo buffer eventually flushes they all release simultaneously,
	// flooding the GC with many objects at once and corrupting FUObjectHashTables before
	// ShrinkUObjectHashTables runs. Creating with RF_Transient instead makes Modify() a no-op
	// (UObject::Modify checks RF_Transactional before recording) and prevents the accumulation.
	UPCGGraphInstance* GraphInstance = NewObject<UPCGGraphInstance>(PCGSubsystem, MakeUniqueObjectName(PCGSubsystem, UPCGGraphInstance::StaticClass(), Graph->GetFName()), RF_Transient);
	if (!GraphInstance)
	{
		return MakeErrorResult<UPCGExecuteGraphInstanceAsyncResult>(TEXT("Error: Failed to create graph instance"));
	}

	GraphInstance->SetGraph(Graph);

	const FString GraphName = Graph->GetFName().ToString();
	const FInstancedPropertyBag* PropertyBag = GraphInstance->GetUserParametersStruct();
	if (!PropertyBag)
	{
		return MakeErrorResult<UPCGExecuteGraphInstanceAsyncResult>(FString::Printf(TEXT("Error: Failed to get property bag for graph '%s'"), *GraphName));
	}

	TArray<FPCGNodeExecutionMessage> WarningMessages;
	TSharedPtr<FJsonObject> ValidParams = MakeShared<FJsonObject>();
	for (const TPair<FString, FString>& Param : Params)
	{
		const FName ParamName(*Param.Key);
		if (!PropertyBag->FindPropertyDescByName(ParamName))
		{
			FPCGNodeExecutionMessage& Warning = WarningMessages.AddDefaulted_GetRef();
			Warning.Message = FString::Printf(TEXT("Warning: Parameter '%s' not found on graph '%s'"), *Param.Key, *GraphName);
			Warning.Severity = PCGEditorScripting::Graph::VerbosityToString(ELogVerbosity::Warning);
			continue;
		}

		TSharedPtr<FJsonValue> JsonValue;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Param.Value);
		if (!FJsonSerializer::Deserialize(Reader, JsonValue) || !JsonValue.IsValid())
		{
			JsonValue = MakeShared<FJsonValueString>(Param.Value);
		}

		ValidParams->SetField(Param.Key, JsonValue);
	}

	if (ValidParams->Values.Num() > 0)
	{
		if (!PCGEditorScripting::Graph::SetGraphInstanceParams(GraphInstance, PCGEditorScripting::Json::ToJsonString(ValidParams)))
		{
			return MakeErrorResult<UPCGExecuteGraphInstanceAsyncResult>(TEXT("Error: Failed to apply graph instance parameters"));
		}
	}

	UPCGExecuteGraphInstanceAsyncResult* AsyncResult = NewObject<UPCGExecuteGraphInstanceAsyncResult>();

	FPCGDefaultWorldObjectExecutionSourceParams ExecutionParams;
	ExecutionParams.GraphInterface = GraphInstance;
	ExecutionParams.WorldObject = PCGSubsystem;
	ExecutionParams.bFireAndForgetExecution = true;
	ExecutionParams.GenerationCallback = FPCGOnEditorGenerationDone::CreateLambda(
		[WarningMessages, AsyncResult = TStrongObjectPtr(AsyncResult)](
			IPCGGraphExecutionSource* ExecutionSource, EPCGGenerationStatus Status)
		{
			ensure(IsInGameThread());
			TArray<FPCGNodeExecutionMessage> Messages = WarningMessages;

			const PCGUtils::FExtraCapture& Capture = ExecutionSource->GetExecutionState().GetExtraCapture();
			const TMap<TWeakObjectPtr<const UPCGNode>, TArray<PCGUtils::FCapturedMessage>>& NodeToMessageMap = Capture.GetCapturedMessages();
			for (const TPair<TWeakObjectPtr<const UPCGNode>, TArray<PCGUtils::FCapturedMessage>>& Pair : NodeToMessageMap)
			{
				const UPCGNode* Node = Pair.Key.Get();
				if (!Node)
				{
					continue;
				}
				const FString NodeName = Node->GetFName().ToString();
				for (const PCGUtils::FCapturedMessage& CapturedMessage : Pair.Value)
				{
					FPCGNodeExecutionMessage& Entry = Messages.AddDefaulted_GetRef();
					Entry.Message = CapturedMessage.Message;
					Entry.Severity = PCGEditorScripting::Graph::VerbosityToString(CapturedMessage.Verbosity);
					Entry.ReporterNode = NodeName;
				}
			}

			if (Status == EPCGGenerationStatus::Completed)
			{
				AsyncResult->SetValue(MoveTemp(Messages));
			}
			else if (Messages.IsEmpty())
			{
				AsyncResult->SetError(TEXT("Error: Graph execution aborted. Unknown Issue"));
			}
			else
			{
				TArray<TSharedPtr<FJsonValue>> MessageJsonValues;
				MessageJsonValues.Reserve(Messages.Num());
				for (const FPCGNodeExecutionMessage& Msg : Messages)
				{
					TSharedPtr<FJsonObject> MessageJson = MakeShared<FJsonObject>();
					MessageJson->SetStringField(TEXT("message"), Msg.Message);
					MessageJson->SetStringField(TEXT("severity"), Msg.Severity);
					MessageJson->SetStringField(TEXT("reporter_node"), Msg.ReporterNode);
					MessageJsonValues.Add(MakeShared<FJsonValueObject>(MoveTemp(MessageJson)));
				}
				AsyncResult->SetError(FString::Printf(TEXT("Error: Graph execution aborted. ErrorMessages: '%s'"),
					*PCGEditorScripting::Json::ToJsonString(MessageJsonValues)));
			}
		}
	);

	UPCGDefaultWorldObjectExecutionSource* ExecutionSource = IPCGBaseSubsystem::CreateExecutionSource<UPCGDefaultWorldObjectExecutionSource>(ExecutionParams);
	if (!ExecutionSource)
	{
		AsyncResult->SetError(TEXT("Error: Failed to create execution source"));
	}

	return AsyncResult;
}
