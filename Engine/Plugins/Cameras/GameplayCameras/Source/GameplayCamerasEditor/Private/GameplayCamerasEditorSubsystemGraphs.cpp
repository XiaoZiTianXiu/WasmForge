// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GameplayCamerasEditorSubsystem.h"

#include "Misc/EngineVersionComparison.h"

// Matches the header: script access needs ToolsetCore and AssetScriptingUtils, which are new in 6.0.
#if UE_VERSION_NEWER_THAN_OR_EQUAL(6,0,0)

#include "AssetScriptingUtils.h"
#include "BlueprintActionDatabase.h"
#include "Build/CameraAssetBuilder.h"
#include "Build/CameraBuildLog.h"
#include "Build/CameraBuildStatus.h"
#include "Build/CameraRigAssetBuilder.h"
#include "Build/CameraShakeAssetBuilder.h"
#include "Compat/EditorCompat.h"
#include "Core/BaseCameraObject.h"
#include "Core/CameraAsset.h"
#include "Core/CameraRigAsset.h"
#include "Core/CameraShakeAsset.h"
#include "Core/CameraVariableCollection.h"
#include "Core/ObjectTreeGraphComment.h"
#include "Core/ObjectTreeGraphObject.h"
#include "Core/CameraObjectInterface.h"
#include "Editor.h"
#include "Editors/CameraObjectGraphSchemaBase.h"
#include "Editors/CameraRigCameraNodeGraphSchema.h"
#include "Editors/CameraRigTransitionGraphSchema.h"
#include "Editors/CameraShakeCameraNodeGraphSchema.h"
#include "Editors/CameraSharedTransitionGraphSchema.h"
#include "Editors/ObjectTreeGraph.h"
#include "Editors/ObjectTreeGraphCommentNode.h"
#include "Editors/ObjectTreeGraphNode.h"
#include "Editors/ObjectTreeGraphSchema.h"
#include "GameplayCamerasEditorSubsystemScripting.h"
#include "IGameplayCamerasLiveEditManager.h"
#include "IGameplayCamerasModule.h"
#include "Kismet/KismetSystemLibrary.h"
#include "ScopedTransaction.h"
#include "UObject/Package.h"
#include "UObject/Stack.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "GameplayCamerasEditorSubsystemGraphs"

namespace UE::Cameras::Private::Graphs
{
	using UE::Cameras::Private::CheckScriptAccess;
	using UE::Cameras::Private::FindInterfaceParameter;
	using UE::Cameras::Private::RaiseScriptingError;

	struct FGraphKind
	{
		FName Name;
		TSubclassOf<UCameraObjectGraphSchemaBase> SchemaClass;
	};

	// The graphs each asset editor shows, by the name scripts use. The shake editor's graph has no name of its own.
	TArray<FGraphKind> GetGraphKinds(const UObject& Asset)
	{
		if (Asset.IsA<UCameraRigAsset>())
		{
			return { { TEXT("NodeTree"), UCameraRigCameraNodeGraphSchema::StaticClass() }, { TEXT("Transitions"), UCameraRigTransitionGraphSchema::StaticClass() } };
		}
		if (Asset.IsA<UCameraAsset>())
		{
			return { { TEXT("SharedTransitions"), UCameraSharedTransitionGraphSchema::StaticClass() } };
		}
		if (Asset.IsA<UCameraShakeAsset>())
		{
			return { { TEXT("NodeTree"), UCameraShakeCameraNodeGraphSchema::StaticClass() } };
		}
		return {};
	}

	bool CheckAssetAccess(UObject* Asset, bool bForWriting)
	{
		if (!Asset)
		{
			RaiseScriptingError(TEXT("Pass a camera asset, camera rig or camera shake; got None"));
			return false;
		}
		return CheckScriptAccess(*Asset, bForWriting);
	}

	FString GetPinName(const UEdGraphPin& Pin)
	{
		if (Pin.PinType.PinCategory == UObjectTreeGraphSchema::PC_Self)
		{
			return TEXT("Self");
		}
		if (Pin.PinType.PinSubCategory == UObjectTreeGraphSchema::PSC_ArrayPropertyItem)
		{
			const UObjectTreeGraphNode* Node = Cast<UObjectTreeGraphNode>(Pin.GetOwningNode());
			const FProperty* Property = Node ? Node->GetPropertyForPin(&Pin) : nullptr;
			if (Property)
			{
				return FString::Printf(TEXT("%s[%d]"), *Property->GetName(), Node->GetIndexOfArrayPin(&Pin));
			}
		}
		return Pin.PinName.ToString();
	}

	FString GetPinKind(const UEdGraphPin& Pin)
	{
		if (Pin.PinType.PinCategory == UObjectTreeGraphSchema::PC_Self)
		{
			return TEXT("Self");
		}
		if (Pin.PinType.PinCategory == UObjectTreeGraphSchema::PC_Property)
		{
			if (Pin.PinType.PinSubCategory == UObjectTreeGraphSchema::PSC_ArrayProperty)
			{
				return TEXT("Array");
			}
			if (Pin.PinType.PinSubCategory == UObjectTreeGraphSchema::PSC_ArrayPropertyItem)
			{
				return TEXT("ArrayItem");
			}
			return TEXT("Object");
		}
		return Pin.PinType.PinCategory.ToString();
	}

	UObject* GetNodeObject(const UEdGraphNode* Node)
	{
		if (const UObjectTreeGraphNode* ObjectNode = Cast<UObjectTreeGraphNode>(Node))
		{
			return ObjectNode->GetObject();
		}
		if (const UObjectTreeGraphCommentNode* CommentNode = Cast<UObjectTreeGraphCommentNode>(Node))
		{
			return CommentNode->GetObject();
		}
		return nullptr;
	}

	/** The base name of the graphs built for scripted calls, so that the open-editor refresh can tell them from asset editor graphs. */
	const FName ScriptGraphBaseName(TEXT("ScriptCameraGraph"));

	/** A camera graph built as the asset editor builds it, for one scripted call. */
	class FScriptCameraGraph
	{
	public:
		/** Builds the graph; raises and returns false when the asset or graph name is not one. */
		bool Open(UObject* InAsset, FName InGraph, bool bForWriting)
		{
			if (!CheckAssetAccess(InAsset, bForWriting))
			{
				return false;
			}

			const TArray<FGraphKind> Kinds = GetGraphKinds(*InAsset);
			if (Kinds.IsEmpty())
			{
				RaiseScriptingError(FString::Printf(TEXT("'%s' is not a camera asset, camera rig or camera shake"), *InAsset->GetName()));
				return false;
			}
			const FGraphKind* Kind = Kinds.FindByPredicate([InGraph](const FGraphKind& Candidate) { return Candidate.Name == InGraph; });
			if (!Kind)
			{
				TArray<FString> Names;
				for (const FGraphKind& Candidate : Kinds)
				{
					Names.Add(Candidate.Name.ToString());
				}
				RaiseScriptingError(FString::Printf(TEXT("'%s' has no graph '%s'; its graphs are: %s"), *InAsset->GetName(), *InGraph.ToString(), *FString::Join(Names, TEXT(", "))));
				return false;
			}

			// The graph schema applies every edit inside a transaction, which needs the editor's undo buffer (a commandlet has none).
			if (bForWriting && (!GEditor || !GEditor->CanTransact()))
			{
				RaiseScriptingError(TEXT("Camera graph edits need the editor's undo history, which this process does not have; run the script in the editor"));
				return false;
			}

			Asset = InAsset;
			GraphName = InGraph;
			const FObjectTreeGraphConfig GraphConfig = Kind->SchemaClass->GetDefaultObject<UCameraObjectGraphSchemaBase>()->BuildGraphConfig();
			const FName ScriptGraphName = MakeUniqueObjectName(GetTransientPackage(), UObjectTreeGraph::StaticClass(), ScriptGraphBaseName);
			Graph.Reset(NewObject<UObjectTreeGraph>(GetTransientPackage(), ScriptGraphName, RF_Transactional | RF_Transient));
			Graph->Schema = Kind->SchemaClass;
			Graph->Reset(InAsset, GraphConfig);
			return true;
		}

		UObjectTreeGraph* Get() const { return Graph.Get(); }
		UObject* GetAsset() const { return Asset; }
		const UObjectTreeGraphSchema* GetSchema() const { return CastChecked<UObjectTreeGraphSchema>(Graph->GetSchema()); }
		FName GetInternalGraphName() const { return Graph->GetConfig().GraphName; }

		/** The node of an object in this graph, or null after raising. The asset itself has a node in each of its graphs. */
		UEdGraphNode* FindNode(const UObject* Object) const
		{
			if (!Object)
			{
				RaiseScriptingError(TEXT("Pass an object of the graph; got None"));
				return nullptr;
			}
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				if (GetNodeObject(Node) == Object)
				{
					return Node;
				}
			}
			RaiseScriptingError(FString::Printf(TEXT("'%s' is not in the '%s' graph of '%s'; see GetCameraGraphObjects"), *Object->GetName(), *GraphName.ToString(), *Asset->GetName()));
			return nullptr;
		}

		/** A pin of an object's node, named as GetCameraGraphPins names it, or null after raising. */
		UEdGraphPin* FindPin(const UObject* Object, const FString& PinName) const
		{
			UEdGraphNode* Node = FindNode(Object);
			if (!Node)
			{
				return nullptr;
			}
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (GetPinName(*Pin) == PinName)
				{
					return Pin;
				}
			}
			RaiseScriptingError(FString::Printf(TEXT("'%s' has no pin '%s'; see GetCameraGraphPins"), *Object->GetName(), *PinName));
			return nullptr;
		}

		/**
		 * Rebuilds the graphs of open asset editors that show this graph, which do not watch the asset for edits made elsewhere.
		 * Call inside the edit's transaction, so that undo restores those graphs with the asset.
		 */
		void RefreshOpenEditorGraphs() const
		{
			const FName InternalGraphName = GetInternalGraphName();
			for (TObjectIterator<UObjectTreeGraph> GraphIt; GraphIt; ++GraphIt)
			{
				if (!GraphIt->GetFName().IsEqual(ScriptGraphBaseName, ENameCase::IgnoreCase, false)
					&& GraphIt->GetRootObject() == Asset && GraphIt->GetConfig().GraphName == InternalGraphName)
				{
					GraphIt->RebuildGraph();
				}
			}
		}

		/** The classes the graph's add menu offers. */
		TArray<UClass*> GetPlaceableClasses() const
		{
			TArray<UClass*> Classes;
			for (TObjectIterator<UClass> ClassIt; ClassIt; ++ClassIt)
			{
				if (ClassIt->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists | CLASS_Hidden | CLASS_NotPlaceable)
					|| !Graph->GetConfig().IsConnectable(*ClassIt)
					|| !Graph->GetConfig().GetObjectClassConfigs(*ClassIt).CanCreateNew())
				{
					continue;
				}
				Classes.Add(*ClassIt);
			}
			return Classes;
		}

	private:
		TStrongObjectPtr<UObjectTreeGraph> Graph;
		UObject* Asset = nullptr;
		FName GraphName;
	};

	enum class EGraphEditKind : uint8
	{
		/** Changes what the asset builds, so its build status becomes dirty. */
		Content,
		/** Changes only the layout or comments. */
		Layout,
	};

	/** One scripted edit: a single undo step that ends by rebuilding the open editors' graphs. */
	class FScopedGraphEdit
	{
	public:
		FScopedGraphEdit(const FScriptCameraGraph& InGraph, const FText& InDescription, EGraphEditKind InKind = EGraphEditKind::Content)
			: Transaction(InDescription), Graph(InGraph), Kind(InKind)
		{
		}
		~FScopedGraphEdit()
		{
			if (Kind == EGraphEditKind::Content)
			{
				if (IHasCameraBuildStatus* Buildable = Cast<IHasCameraBuildStatus>(Graph.GetAsset()))
				{
					Buildable->DirtyBuildStatus();
				}
			}
			Graph.RefreshOpenEditorGraphs();
		}
	private:
		FScopedTransaction Transaction;
		const FScriptCameraGraph& Graph;
		EGraphEditKind Kind;
	};

	/**
	 * Breaks each link of a pin on its own, output pin first. The schema's break-all clears only the first property linked to
	 * a self pin, which leaves a node that two properties reference linked to the second.
	 */
	void BreakEachPinLink(const UObjectTreeGraphSchema& Schema, UEdGraphPin& Pin)
	{
		const TArray<UEdGraphPin*> LinkedPins = Pin.LinkedTo;
		for (UEdGraphPin* LinkedPin : LinkedPins)
		{
			const bool bPinIsOutput = Pin.Direction == EGPD_Output;
			Schema.BreakSinglePinLink(bPinIsOutput ? &Pin : LinkedPin, bPinIsOutput ? LinkedPin : &Pin);
		}
	}

	/** Whether linking a node's self pin to a property pin would make the node its own ancestor, which the camera node hierarchy cannot build. */
	bool WouldLinkCreateCycle(const UEdGraphPin& PropertyPin, const UEdGraphPin& SelfPin)
	{
		const UEdGraphNode* ChildNode = SelfPin.GetOwningNode();
		TArray<const UEdGraphNode*> NodesToVisit{ PropertyPin.GetOwningNode() };
		TSet<const UEdGraphNode*> VisitedNodes;
		while (!NodesToVisit.IsEmpty())
		{
			const UEdGraphNode* Node = NodesToVisit.Pop();
			if (Node == ChildNode)
			{
				return true;
			}
			bool bAlreadyVisited = false;
			VisitedNodes.Add(Node, &bAlreadyVisited);
			const UObjectTreeGraphNode* ObjectNode = Cast<UObjectTreeGraphNode>(Node);
			const UEdGraphPin* NodeSelfPin = ObjectNode ? ObjectNode->GetSelfPin() : nullptr;
			if (bAlreadyVisited || !NodeSelfPin)
			{
				continue;
			}
			for (const UEdGraphPin* ParentPin : NodeSelfPin->LinkedTo)
			{
				NodesToVisit.Add(ParentPin->GetOwningNode());
			}
		}
		return false;
	}

	/** The other pin of an object's node that a link joins, or null after raising. */
	UEdGraphPin* FindLinkedPin(UEdGraphPin& PinA, UEdGraphPin& PinB)
	{
		if (!PinA.LinkedTo.Contains(&PinB))
		{
			RaiseScriptingError(FString::Printf(TEXT("Pin '%s' is not linked to pin '%s'"), *GetPinName(PinA), *GetPinName(PinB)));
			return nullptr;
		}
		return &PinB;
	}

	FString GetBuildStatusName(UObject& Asset)
	{
		const IHasCameraBuildStatus* BuildStatus = Cast<IHasCameraBuildStatus>(&Asset);
		return BuildStatus ? StaticEnum<ECameraBuildStatus>()->GetNameStringByValue(static_cast<int64>(BuildStatus->GetBuildStatus())) : FString();
	}
}

TArray<FName> UGameplayCamerasEditorSubsystem::GetCameraGraphNames(UObject* Asset)
{
	using namespace UE::Cameras::Private::Graphs;

	TArray<FName> Names;
	// CheckAssetAccess raises for None; testing Asset too lets static analysis see that it is set below.
	if (!CheckAssetAccess(Asset, false) || Asset == nullptr)
	{
		return Names;
	}
	const TArray<FGraphKind> Kinds = GetGraphKinds(*Asset);
	if (Kinds.IsEmpty())
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' is not a camera asset, camera rig or camera shake"), *Asset->GetName()));
		return Names;
	}
	for (const FGraphKind& Kind : Kinds)
	{
		Names.Add(Kind.Name);
	}
	return Names;
}

TArray<UObject*> UGameplayCamerasEditorSubsystem::GetCameraGraphObjects(UObject* Asset, FName Graph)
{
	using namespace UE::Cameras::Private::Graphs;

	TArray<UObject*> Objects;
	FScriptCameraGraph CameraGraph;
	if (!CameraGraph.Open(Asset, Graph, false))
	{
		return Objects;
	}
	for (const UEdGraphNode* Node : CameraGraph.Get()->Nodes)
	{
		UObject* Object = GetNodeObject(Node);
		if (Object && Object != Asset)
		{
			Objects.Add(Object);
		}
	}
	return Objects;
}

TArray<UClass*> UGameplayCamerasEditorSubsystem::GetCameraGraphNodeClasses(UObject* Asset, FName Graph)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	return CameraGraph.Open(Asset, Graph, false) ? CameraGraph.GetPlaceableClasses() : TArray<UClass*>();
}

UObject* UGameplayCamerasEditorSubsystem::AddCameraGraphNode(UObject* Asset, FName Graph, UClass* NodeClass, FVector2D Position)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	if (!CameraGraph.Open(Asset, Graph, true))
	{
		return nullptr;
	}
	if (!NodeClass || !CameraGraph.GetPlaceableClasses().Contains(NodeClass))
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' cannot be placed in the '%s' graph; see GetCameraGraphNodeClasses"), *GetNameSafe(NodeClass), *Graph.ToString()));
		return nullptr;
	}

	const FScopedGraphEdit Edit(CameraGraph, LOCTEXT("AddNode", "Add Node"));
	FObjectTreeGraphSchemaAction_NewNode Action;
	Action.ObjectClass = NodeClass;
	UEdGraphNode* NewNode = Action.PerformAction(CameraGraph.Get(), nullptr, FSlateCompatVector2f(Position.X, Position.Y), false);
	UObject* NewObject = GetNodeObject(NewNode);
	if (!NewObject)
	{
		RaiseScriptingError(FString::Printf(TEXT("The '%s' graph did not create a '%s' node"), *Graph.ToString(), *NodeClass->GetName()));
	}
	return NewObject;
}

UObjectTreeGraphComment* UGameplayCamerasEditorSubsystem::AddCameraGraphComment(UObject* Asset, FName Graph, const FString& Text, FVector2D Position, FVector2D Size)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	if (!CameraGraph.Open(Asset, Graph, true))
	{
		return nullptr;
	}
	if (Size.X <= 0 || Size.Y <= 0)
	{
		RaiseScriptingError(TEXT("A comment box needs a positive width and height"));
		return nullptr;
	}

	const FScopedGraphEdit Edit(CameraGraph, LOCTEXT("AddComment", "Add Comment"), EGraphEditKind::Layout);
	FObjectTreeGraphSchemaAction_NewComment Action;
	UEdGraphNode* NewNode = Action.PerformAction(CameraGraph.Get(), nullptr, FSlateCompatVector2f(Position.X, Position.Y), false);
	UObjectTreeGraphComment* Comment = Cast<UObjectTreeGraphComment>(GetNodeObject(NewNode));
	if (!Comment)
	{
		RaiseScriptingError(FString::Printf(TEXT("The '%s' graph did not create a comment box"), *Graph.ToString()));
		return nullptr;
	}
	// Without an open editor the action has no selection bounds, and only resizing a node writes its size back.
	Comment->Modify();
	Comment->CommentText = Text;
	Comment->GraphNodeSize = FIntVector2(FMath::RoundToInt(Size.X), FMath::RoundToInt(Size.Y));
	return Comment;
}

void UGameplayCamerasEditorSubsystem::RemoveCameraGraphObject(UObject* Asset, FName Graph, UObject* Object)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	UEdGraphNode* Node = CameraGraph.Open(Asset, Graph, true) ? CameraGraph.FindNode(Object) : nullptr;
	if (!Node)
	{
		return;
	}
	if (Object == Asset || !Node->CanUserDeleteNode())
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' cannot be deleted from the '%s' graph"), *Object->GetName(), *Graph.ToString()));
		return;
	}

	const FScopedGraphEdit Edit(CameraGraph, LOCTEXT("DeleteNode", "Delete Node"), Object->IsA<UObjectTreeGraphComment>() ? EGraphEditKind::Layout : EGraphEditKind::Content);
	if (CameraGraph.GetSchema()->SafeDeleteNodeFromGraph(CameraGraph.Get(), Node))
	{
		Node->DestroyNode();
	}
}

TArray<UObject*> UGameplayCamerasEditorSubsystem::CopyCameraGraphObjects(UObject* SourceAsset, FName SourceGraph, const TArray<UObject*>& Objects,
	UObject* TargetAsset, FName TargetGraph, FVector2D Offset)
{
	using namespace UE::Cameras::Private::Graphs;

	TArray<UObject*> Copies;
	FScriptCameraGraph Source;
	FScriptCameraGraph Target;
	if (!Source.Open(SourceAsset, SourceGraph, false) || !Target.Open(TargetAsset, TargetGraph, true))
	{
		return Copies;
	}
	if (Objects.IsEmpty())
	{
		RaiseScriptingError(TEXT("Pass the objects to copy"));
		return Copies;
	}

	FGraphPanelSelectionSet SelectedNodes;
	for (UObject* Object : Objects)
	{
		UEdGraphNode* Node = Source.FindNode(Object);
		if (!Node)
		{
			return Copies;
		}
		if (Object == SourceAsset || !Node->CanDuplicateNode())
		{
			RaiseScriptingError(FString::Printf(TEXT("'%s' cannot be copied"), *Object->GetName()));
			return Copies;
		}
		if (!Object->IsA<UObjectTreeGraphComment>() && !Target.Get()->GetConfig().IsConnectable(Object->GetClass()))
		{
			RaiseScriptingError(FString::Printf(TEXT("'%s' cannot be placed in the '%s' graph"), *Object->GetName(), *TargetGraph.ToString()));
			return Copies;
		}
		// As in the editor, one copy takes objects with a single outer; the exporter would drop the others.
		if (Object->GetOuter() != Objects[0]->GetOuter())
		{
			RaiseScriptingError(FString::Printf(TEXT("'%s' and '%s' belong to different objects and cannot be copied together"), *Objects[0]->GetName(), *Object->GetName()));
			return Copies;
		}
		SelectedNodes.Add(Node);
	}

	const FString ExportedText = Source.GetSchema()->ExportNodesToText(SelectedNodes, true, false);
	if (!Target.GetSchema()->CanImportNodesFromText(Target.Get(), ExportedText))
	{
		RaiseScriptingError(FString::Printf(TEXT("The '%s' graph does not accept these objects"), *TargetGraph.ToString()));
		return Copies;
	}

	const bool bOnlyComments = !Objects.ContainsByPredicate([](const UObject* Object) { return !Object->IsA<UObjectTreeGraphComment>(); });
	const FScopedGraphEdit Edit(Target, LOCTEXT("PasteNodes", "Paste Nodes"), bOnlyComments ? EGraphEditKind::Layout : EGraphEditKind::Content);
	TArray<UEdGraphNode*> PastedNodes;
	Target.GetSchema()->ImportNodesFromText(Target.Get(), ExportedText, PastedNodes);
	for (UEdGraphNode* PastedNode : PastedNodes)
	{
		PastedNode->NodePosX += FMath::RoundToInt(Offset.X);
		PastedNode->NodePosY += FMath::RoundToInt(Offset.Y);
		if (UObjectTreeGraphNode* ObjectNode = Cast<UObjectTreeGraphNode>(PastedNode))
		{
			ObjectNode->OnGraphNodeMoved(true);
		}
		else if (UObjectTreeGraphCommentNode* CommentNode = Cast<UObjectTreeGraphCommentNode>(PastedNode))
		{
			CommentNode->OnGraphNodeMoved(true);
		}
		if (UObject* Copy = GetNodeObject(PastedNode))
		{
			Copies.Add(Copy);
		}
	}
	return Copies;
}

TArray<FGameplayCameraGraphPin> UGameplayCamerasEditorSubsystem::GetCameraGraphPins(UObject* Asset, FName Graph, UObject* Object)
{
	using namespace UE::Cameras::Private::Graphs;

	TArray<FGameplayCameraGraphPin> Pins;
	FScriptCameraGraph CameraGraph;
	const UEdGraphNode* Node = CameraGraph.Open(Asset, Graph, false) ? CameraGraph.FindNode(Object) : nullptr;
	if (!Node)
	{
		return Pins;
	}
	for (const UEdGraphPin* Pin : Node->Pins)
	{
		FGameplayCameraGraphPin& ScriptPin = Pins.AddDefaulted_GetRef();
		ScriptPin.Name = GetPinName(*Pin);
		ScriptPin.Kind = GetPinKind(*Pin);
		ScriptPin.bIsInput = Pin->Direction == EGPD_Input;
		for (const UEdGraphPin* LinkedPin : Pin->LinkedTo)
		{
			FGameplayCameraGraphPinLink& Link = ScriptPin.Links.AddDefaulted_GetRef();
			Link.Object = GetNodeObject(LinkedPin->GetOwningNode());
			Link.Pin = GetPinName(*LinkedPin);
		}
	}
	return Pins;
}

void UGameplayCamerasEditorSubsystem::ConnectCameraGraphPins(UObject* Asset, FName Graph, UObject* ObjectA, const FString& PinA, UObject* ObjectB, const FString& PinB)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	if (!CameraGraph.Open(Asset, Graph, true))
	{
		return;
	}
	UEdGraphPin* GraphPinA = CameraGraph.FindPin(ObjectA, PinA);
	UEdGraphPin* GraphPinB = GraphPinA ? CameraGraph.FindPin(ObjectB, PinB) : nullptr;
	if (!GraphPinB)
	{
		return;
	}

	// The editor hides an array's own pin and shows only its items; the schema cannot link the array pin itself.
	for (const UEdGraphPin* GraphPin : { GraphPinA, GraphPinB })
	{
		if (GraphPin->bHidden)
		{
			RaiseScriptingError(FString::Printf(TEXT("'%s' is an array; link one of its items, adding one with AddCameraGraphArrayPin if needed"), *GetPinName(*GraphPin)));
			return;
		}
	}
	if (GraphPinA->LinkedTo.Contains(GraphPinB))
	{
		RaiseScriptingError(FString::Printf(TEXT("Pin '%s' is already linked to pin '%s'"), *PinA, *PinB));
		return;
	}

	const FPinConnectionResponse Response = CameraGraph.GetSchema()->CanCreateConnection(GraphPinA, GraphPinB);
	if (Response.Response == CONNECT_RESPONSE_DISALLOW)
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' cannot be linked to '%s': %s"), *PinA, *PinB, *Response.Message.ToString()));
		return;
	}
	// A camera parameter, variable or context data input takes one driver; the schema would add a second, which the build rejects.
	const UEdGraphPin* InputPin = GraphPinA->Direction == EGPD_Input ? GraphPinA : GraphPinB;
	if (Response.Response == CONNECT_RESPONSE_MAKE && InputPin->PinType.PinCategory != UObjectTreeGraphSchema::PC_Self && !InputPin->LinkedTo.IsEmpty())
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' is already driven by '%s'; disconnect it first"),
			*GetPinName(*InputPin), *GetNameSafe(GetNodeObject(InputPin->LinkedTo[0]->GetOwningNode()))));
		return;
	}
	const bool bAIsSelf = GraphPinA->PinType.PinCategory == UObjectTreeGraphSchema::PC_Self;
	const UEdGraphPin* PropertyPin = bAIsSelf ? GraphPinB : GraphPinA;
	const UEdGraphPin* SelfPin = bAIsSelf ? GraphPinA : GraphPinB;
	if (PropertyPin->PinType.PinCategory == UObjectTreeGraphSchema::PC_Property && SelfPin->PinType.PinCategory == UObjectTreeGraphSchema::PC_Self
		&& WouldLinkCreateCycle(*PropertyPin, *SelfPin))
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' cannot be linked to '%s': the node would become its own ancestor"), *PinA, *PinB));
		return;
	}

	const FScopedGraphEdit Edit(CameraGraph, LOCTEXT("ConnectPins", "Connect Pins"));
	// The base schema breaks the links a new one replaces without clearing the properties they set, so break them here first.
	const bool bBreakA = Response.Response == CONNECT_RESPONSE_BREAK_OTHERS_A || Response.Response == CONNECT_RESPONSE_BREAK_OTHERS_AB;
	const bool bBreakB = Response.Response == CONNECT_RESPONSE_BREAK_OTHERS_B || Response.Response == CONNECT_RESPONSE_BREAK_OTHERS_AB;
	if (bBreakA)
	{
		BreakEachPinLink(*CameraGraph.GetSchema(), *GraphPinA);
	}
	if (bBreakB)
	{
		BreakEachPinLink(*CameraGraph.GetSchema(), *GraphPinB);
	}
	if (!CameraGraph.GetSchema()->TryCreateConnection(GraphPinA, GraphPinB))
	{
		RaiseScriptingError(FString::Printf(TEXT("The graph did not link '%s' to '%s'"), *PinA, *PinB));
	}
}

void UGameplayCamerasEditorSubsystem::DisconnectCameraGraphPins(UObject* Asset, FName Graph, UObject* ObjectA, const FString& PinA, UObject* ObjectB, const FString& PinB)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	if (!CameraGraph.Open(Asset, Graph, true))
	{
		return;
	}
	UEdGraphPin* GraphPinA = CameraGraph.FindPin(ObjectA, PinA);
	UEdGraphPin* GraphPinB = GraphPinA ? CameraGraph.FindPin(ObjectB, PinB) : nullptr;
	if (GraphPinB && FindLinkedPin(*GraphPinA, *GraphPinB))
	{
		// The camera schemas match a parameter or value link by its source, the output pin, so pass that first in either case.
		const bool bAIsOutput = GraphPinA->Direction == EGPD_Output;
		const FScopedGraphEdit Edit(CameraGraph, LOCTEXT("BreakLink", "Break Link"));
		CameraGraph.GetSchema()->BreakSinglePinLink(bAIsOutput ? GraphPinA : GraphPinB, bAIsOutput ? GraphPinB : GraphPinA);
	}
}

void UGameplayCamerasEditorSubsystem::BreakCameraGraphPinLinks(UObject* Asset, FName Graph, UObject* Object, const FString& Pin)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	UEdGraphPin* GraphPin = CameraGraph.Open(Asset, Graph, true) ? CameraGraph.FindPin(Object, Pin) : nullptr;
	if (!GraphPin)
	{
		return;
	}
	if (GraphPin->LinkedTo.IsEmpty())
	{
		RaiseScriptingError(FString::Printf(TEXT("Pin '%s' has no links"), *Pin));
		return;
	}
	const FScopedGraphEdit Edit(CameraGraph, LOCTEXT("BreakLinks", "Break Links"));
	BreakEachPinLink(*CameraGraph.GetSchema(), *GraphPin);
}

FString UGameplayCamerasEditorSubsystem::AddCameraGraphArrayPin(UObject* Asset, FName Graph, UObject* Object, const FString& ArrayPin, int32 Index)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	UEdGraphPin* GraphPin = CameraGraph.Open(Asset, Graph, true) ? CameraGraph.FindPin(Object, ArrayPin) : nullptr;
	if (!GraphPin)
	{
		return FString();
	}
	if (GetPinKind(*GraphPin) != TEXT("Array"))
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' is not an array pin"), *ArrayPin));
		return FString();
	}
	const int32 NumItems = GraphPin->SubPins.Num();
	if (Index < -1 || Index > NumItems)
	{
		RaiseScriptingError(FString::Printf(TEXT("Index %d is out of range; '%s' has %d items (use -1 to add at the end)"), Index, *ArrayPin, NumItems));
		return FString();
	}

	const FScopedGraphEdit Edit(CameraGraph, LOCTEXT("AddPin", "Add Pin"));
	CameraGraph.GetSchema()->InsertArrayItemPin(GraphPin, Index == NumItems ? INDEX_NONE : Index);
	return FString::Printf(TEXT("%s[%d]"), *ArrayPin, Index == INDEX_NONE ? NumItems : Index);
}

void UGameplayCamerasEditorSubsystem::RemoveCameraGraphArrayPin(UObject* Asset, FName Graph, UObject* Object, const FString& ItemPin)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	UEdGraphPin* GraphPin = CameraGraph.Open(Asset, Graph, true) ? CameraGraph.FindPin(Object, ItemPin) : nullptr;
	if (!GraphPin)
	{
		return;
	}
	if (GetPinKind(*GraphPin) != TEXT("ArrayItem"))
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' is not an array item pin"), *ItemPin));
		return;
	}
	const FScopedGraphEdit Edit(CameraGraph, LOCTEXT("RemovePin", "Remove Pin"));
	CameraGraph.GetSchema()->RemoveArrayItemPin(GraphPin);
}

FVector2D UGameplayCamerasEditorSubsystem::GetCameraGraphNodePosition(UObject* Asset, FName Graph, UObject* Object)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	const UEdGraphNode* Node = CameraGraph.Open(Asset, Graph, false) ? CameraGraph.FindNode(Object) : nullptr;
	return Node ? FVector2D(Node->NodePosX, Node->NodePosY) : FVector2D::ZeroVector;
}

void UGameplayCamerasEditorSubsystem::SetCameraGraphNodePosition(UObject* Asset, FName Graph, UObject* Object, FVector2D Position)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	UEdGraphNode* Node = CameraGraph.Open(Asset, Graph, true) ? CameraGraph.FindNode(Object) : nullptr;
	if (!Node)
	{
		return;
	}

	const FScopedGraphEdit Edit(CameraGraph, LOCTEXT("MoveNode", "Move Node"), EGraphEditKind::Layout);
	Node->NodePosX = FMath::RoundToInt(Position.X);
	Node->NodePosY = FMath::RoundToInt(Position.Y);
	if (UObjectTreeGraphNode* ObjectNode = Cast<UObjectTreeGraphNode>(Node))
	{
		ObjectNode->OnGraphNodeMoved(true);
	}
	else if (UObjectTreeGraphCommentNode* CommentNode = Cast<UObjectTreeGraphCommentNode>(Node))
	{
		CommentNode->OnGraphNodeMoved(true);
	}
}

FString UGameplayCamerasEditorSubsystem::GetCameraGraphNodeComment(UObject* Asset, FName Graph, UObject* Object)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	if (!CameraGraph.Open(Asset, Graph, false) || !CameraGraph.FindNode(Object))
	{
		return FString();
	}
	if (const UObjectTreeGraphComment* Comment = Cast<UObjectTreeGraphComment>(Object))
	{
		return Comment->CommentText;
	}
	const IObjectTreeGraphObject* GraphObject = Cast<IObjectTreeGraphObject>(Object);
	return GraphObject ? GraphObject->GetGraphNodeCommentText(CameraGraph.GetInternalGraphName()) : FString();
}

void UGameplayCamerasEditorSubsystem::SetCameraGraphNodeComment(UObject* Asset, FName Graph, UObject* Object, const FString& Comment)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	UEdGraphNode* Node = CameraGraph.Open(Asset, Graph, true) ? CameraGraph.FindNode(Object) : nullptr;
	if (!Node)
	{
		return;
	}
	if (UObjectTreeGraphComment* CommentObject = Cast<UObjectTreeGraphComment>(Object))
	{
		const FScopedGraphEdit Edit(CameraGraph, LOCTEXT("EditComment", "Edit Comment"), EGraphEditKind::Layout);
		CommentObject->Modify();
		CommentObject->CommentText = Comment;
		return;
	}
	const IObjectTreeGraphObject* GraphObject = Cast<IObjectTreeGraphObject>(Object);
	if (!GraphObject || !GraphObject->HasAnySupportFlags(CameraGraph.GetInternalGraphName(), EObjectTreeGraphObjectSupportFlags::CommentText))
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' has no comment bubble"), *Object->GetName()));
		return;
	}
	const FScopedGraphEdit Edit(CameraGraph, LOCTEXT("EditComment", "Edit Comment"), EGraphEditKind::Layout);
	Node->OnUpdateCommentText(Comment);
}

FGameplayCameraGraphCommentBox UGameplayCamerasEditorSubsystem::GetCameraGraphCommentBox(UObject* Asset, FName Graph, UObjectTreeGraphComment* Comment)
{
	using namespace UE::Cameras::Private::Graphs;

	FGameplayCameraGraphCommentBox CommentBox;
	FScriptCameraGraph CameraGraph;
	if (CameraGraph.Open(Asset, Graph, false) && CameraGraph.FindNode(Comment))
	{
		CommentBox.Text = Comment->CommentText;
		CommentBox.Position = FVector2D(Comment->GraphNodePos.X, Comment->GraphNodePos.Y);
		CommentBox.Size = FVector2D(Comment->GraphNodeSize.X, Comment->GraphNodeSize.Y);
		CommentBox.Color = Comment->CommentColor;
	}
	return CommentBox;
}

void UGameplayCamerasEditorSubsystem::SetCameraGraphCommentBox(UObject* Asset, FName Graph, UObjectTreeGraphComment* Comment, FVector2D Size, FLinearColor Color)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	if (!CameraGraph.Open(Asset, Graph, true) || !CameraGraph.FindNode(Comment))
	{
		return;
	}
	if (Size.X <= 0 || Size.Y <= 0)
	{
		RaiseScriptingError(TEXT("A comment box needs a positive width and height"));
		return;
	}

	const FScopedGraphEdit Edit(CameraGraph, LOCTEXT("EditCommentBox", "Edit Comment Box"), EGraphEditKind::Layout);
	Comment->Modify();
	Comment->GraphNodeSize = FIntVector2(FMath::RoundToInt(Size.X), FMath::RoundToInt(Size.Y));
	Comment->CommentColor = Color;
}

UObject* UGameplayCamerasEditorSubsystem::ExposeCameraNodeParameter(UObject* Asset, FName Graph, UObject* Node, const FString& Pin, FVector2D Position)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	UEdGraphPin* GraphPin = CameraGraph.Open(Asset, Graph, true) ? CameraGraph.FindPin(Node, Pin) : nullptr;
	if (!GraphPin)
	{
		return nullptr;
	}
	UBaseCameraObject* CameraObject = Cast<UBaseCameraObject>(Asset);
	if (!CameraObject)
	{
		RaiseScriptingError(TEXT("Only camera rig and camera shake pins can be exposed as interface parameters"));
		return nullptr;
	}
	if (GraphPin->Direction != EGPD_Input
		|| (GraphPin->PinType.PinCategory != UCameraObjectGraphSchemaBase::PC_CameraParameter
			&& GraphPin->PinType.PinCategory != UCameraObjectGraphSchemaBase::PC_CameraVariableReference
			&& GraphPin->PinType.PinCategory != UCameraObjectGraphSchemaBase::PC_CameraContextData))
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' is not a camera parameter pin of a camera node; see GetCameraGraphPins"), *Pin));
		return nullptr;
	}
	if (!GraphPin->LinkedTo.IsEmpty())
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' is already driven; disconnect it first"), *Pin));
		return nullptr;
	}
	if (FindInterfaceParameter(*CameraObject, Pin))
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' already has an interface parameter '%s'; rename it first"), *Asset->GetName(), *Pin));
		return nullptr;
	}

	// The action the graph offers when a wire is dragged off the pin, which works out the parameter's type from it.
	FGraphContextMenuBuilder MenuBuilder(CameraGraph.Get());
	MenuBuilder.FromPin = GraphPin;
	static_cast<const UEdGraphSchema*>(CameraGraph.GetSchema())->GetGraphContextActions(MenuBuilder);
	TSharedPtr<FEdGraphSchemaAction> ExposeAction;
	for (int32 ActionIndex = 0; ActionIndex < MenuBuilder.GetNumActions(); ++ActionIndex)
	{
		TSharedPtr<FEdGraphSchemaAction> Action = MenuBuilder.GetSchemaAction(ActionIndex);
		if (Action && Action->GetTypeId() == FCameraObjectGraphSchemaAction_NewInterfaceParameterNode::StaticGetTypeId())
		{
			ExposeAction = Action;
			break;
		}
	}
	if (!ExposeAction)
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' cannot be exposed as a parameter"), *Pin));
		return nullptr;
	}

	const FScopedGraphEdit Edit(CameraGraph, LOCTEXT("ExposeParameter", "Expose Parameter"));
	const UEdGraphNode* GetterNode = ExposeAction->PerformAction(CameraGraph.Get(), GraphPin, FSlateCompatVector2f(Position.X, Position.Y), false);
	const UCameraObjectInterfaceParameterGetter* Getter = Cast<UCameraObjectInterfaceParameterGetter>(GetNodeObject(GetterNode));
	if (!Getter)
	{
		RaiseScriptingError(FString::Printf(TEXT("The graph did not expose '%s'"), *Pin));
		return nullptr;
	}
	// The exposed parameter, found by the getter's ID; entries whose class failed to load are skipped.
	return Getter->GetInterfaceParameter();
}

UObject* UGameplayCamerasEditorSubsystem::AddCameraParameterGetter(UObject* Asset, FName Graph, const FString& Name, FVector2D Position)
{
	using namespace UE::Cameras::Private::Graphs;

	FScriptCameraGraph CameraGraph;
	if (!CameraGraph.Open(Asset, Graph, true))
	{
		return nullptr;
	}
	const UBaseCameraObject* CameraObject = Cast<UBaseCameraObject>(Asset);
	UCameraObjectInterfaceParameterBase* Parameter = CameraObject ? FindInterfaceParameter(*CameraObject, Name) : nullptr;
	if (!Parameter)
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' has no interface parameter '%s'; see GetCameraParameters"), *Asset->GetName(), *Name));
		return nullptr;
	}

	FCameraObjectGraphSchemaAction_AddInterfaceParameterGetterNode Action;
	Action.InterfaceParameter = Parameter;
	const FScopedGraphEdit Edit(CameraGraph, LOCTEXT("AddParameterGetter", "Add Parameter Getter"));
	return GetNodeObject(Action.PerformAction(CameraGraph.Get(), nullptr, FSlateCompatVector2f(Position.X, Position.Y), false));
}

FGameplayCameraBuildResult UGameplayCamerasEditorSubsystem::BuildCameraAsset(UObject* Asset)
{
	using namespace UE::Cameras;
	using namespace UE::Cameras::Private::Graphs;

	FGameplayCameraBuildResult Result;
	if (!CheckAssetAccess(Asset, true))
	{
		return Result;
	}

	FCameraBuildLog BuildLog;
	FCameraBuildContext BuildContext(BuildLog, ECameraBuildReason::UserAction);
	TArray<const UPackage*> BuiltPackages;
	if (UCameraAsset* CameraAsset = Cast<UCameraAsset>(Asset))
	{
		FCameraAssetBuilder Builder(BuildContext);
		Builder.BuildCamera(CameraAsset);
		for (UObject* BuiltObject : Builder.GetBuiltReferencedAssets())
		{
			if (UCameraRigAsset* BuiltRig = Cast<UCameraRigAsset>(BuiltObject))
			{
				FCameraRigPackages RigPackages;
				BuiltRig->GatherPackages(RigPackages);
				BuiltPackages.Append(RigPackages);
			}
		}
	}
	else if (UCameraRigAsset* CameraRig = Cast<UCameraRigAsset>(Asset))
	{
		FCameraRigAssetBuilder Builder(BuildContext);
		Builder.BuildCameraRig(CameraRig);
		FCameraRigPackages RigPackages;
		CameraRig->GatherPackages(RigPackages);
		BuiltPackages.Append(RigPackages);
	}
	else if (UCameraShakeAsset* CameraShake = Cast<UCameraShakeAsset>(Asset))
	{
		FCameraShakeAssetBuilder Builder(BuildContext);
		Builder.BuildCameraShake(CameraShake);
	}
	else
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' is not a camera asset, camera rig or camera shake"), *Asset->GetName()));
		return Result;
	}

	// As the Build button does, so that running play sessions pick up the rebuilt camera rigs.
	if (const TSharedPtr<IGameplayCamerasLiveEditManager> LiveEditManager = IGameplayCamerasModule::Get().GetLiveEditManager())
	{
		for (const UPackage* BuiltPackage : BuiltPackages)
		{
			LiveEditManager->NotifyPostBuildAsset(BuiltPackage);
		}
	}

	// As the camera asset and camera rig editors do after a build, so Blueprint menus list the current camera rig parameters.
	if (!Asset->IsA<UCameraShakeAsset>())
	{
		if (FBlueprintActionDatabase* ActionDatabase = FBlueprintActionDatabase::TryGet())
		{
			ActionDatabase->RefreshAssetActions(Asset);
		}
	}

	Result.Status = GetBuildStatusName(*Asset);
	for (const FCameraBuildLogMessage& LogMessage : BuildLog.GetMessages())
	{
		FGameplayCameraBuildMessage& Message = Result.Messages.AddDefaulted_GetRef();
		Message.Severity = LogMessage.Severity == EMessageSeverity::Error ? TEXT("Error")
			: LogMessage.Severity == EMessageSeverity::PerformanceWarning ? TEXT("PerformanceWarning")
			: LogMessage.Severity == EMessageSeverity::Warning ? TEXT("Warning")
			: TEXT("Info");
		Message.Object = const_cast<UObject*>(LogMessage.Object);
		Message.Text = LogMessage.Text.ToString();
	}
	return Result;
}

FString UGameplayCamerasEditorSubsystem::GetCameraBuildStatus(UObject* Asset)
{
	using namespace UE::Cameras::Private::Graphs;

	if (!CheckAssetAccess(Asset, false))
	{
		return FString();
	}
	const FString Status = GetBuildStatusName(*Asset);
	if (Status.IsEmpty())
	{
		RaiseScriptingError(FString::Printf(TEXT("'%s' is not a camera asset, camera rig or camera shake"), *Asset->GetName()));
	}
	return Status;
}

UCameraDirector* UGameplayCamerasEditorSubsystem::GetCameraDirector(UCameraAsset* CameraAsset)
{
	using namespace UE::Cameras::Private::Graphs;

	return CheckAssetAccess(CameraAsset, false) ? CameraAsset->GetCameraDirector() : nullptr;
}

TArray<UCameraVariableAsset*> UGameplayCamerasEditorSubsystem::GetCameraVariables(UCameraVariableCollection* Collection)
{
	using namespace UE::Cameras::Private::Graphs;

	TArray<UCameraVariableAsset*> Variables;
	if (!Collection)
	{
		RaiseScriptingError(TEXT("Pass a camera variable collection; got None"));
		return Variables;
	}
	if (CheckAssetAccess(Collection, false))
	{
		Variables.Append(Collection->Variables);
	}
	return Variables;
}

#undef LOCTEXT_NAMESPACE

#endif  // >=6.0.0
