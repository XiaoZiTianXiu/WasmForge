// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaSoundToolsetLibrary.h"

#include "EdGraph/EdGraph.h"
#include "Editor.h"
#include "MetasoundAssetKey.h"
#include "MetasoundAssetManager.h"
#include "MetasoundEditorGraphLayout.h"
#include "MetasoundEditorLiteralValue.h"
#include "MetasoundEditorSubsystem.h"
#include "MetasoundFrontendDataTypeRegistry.h"
#include "MetasoundFrontendDocument.h"
#include "MetasoundFrontendDocumentBuilder.h"
#include "MetasoundFrontendQuery.h"
#include "MetasoundLiteral.h"
#include "MetasoundSettings.h"
#include "ScopedTransaction.h"

#define LOCTEXT_NAMESPACE "MetaSoundToolsetLibrary"

namespace UE::MetaSoundToolset::Private
{
	static const FMetasoundFrontendClass* FindClassForNode(const FMetasoundFrontendNode& Node,
		const TArray<FMetasoundFrontendClass>& Dependencies)
	{
		for (const FMetasoundFrontendClass& Dep : Dependencies)
		{
			if (Dep.ID == Node.ClassID)
			{
				return &Dep;
			}
		}
		return nullptr;
	}

	// Reads a page directly. Switch-and-restore would mutate state the editor shares and post two
	// transactions per read.
	static const FMetasoundFrontendGraph* FindPageGraph(const FMetaSoundFrontendDocumentBuilder& DocBuilder,
		const FGuid& PageId)
	{
		const FMetasoundFrontendDocument& Document = DocBuilder.GetConstDocumentChecked();
		return Document.RootGraph.FindConstGraph(PageId);
	}

	// Reads from the active build page rather than the literal Default page.
	// FMetasoundFrontendGraphClass::GetConstDefaultGraph resolves to DefaultPageID unconditionally,
	// so it returns Default-page topology even after the build page has been switched to Mobile.
	static const FMetasoundFrontendGraph* FindActivePageGraph(const FMetaSoundFrontendDocumentBuilder& DocBuilder)
	{
		return FindPageGraph(DocBuilder, DocBuilder.GetBuildPageID());
	}

	/**
	 * Which vertices carry an edge, for the whole page in one pass.
	 *
	 * Keyed by node as well as vertex so projecting every node on a page costs one walk of the edges
	 * rather than one per node, which is what made reading an N-node graph O(N*E).
	 */
	struct FConnectedVertices
	{
		TSet<TPair<FGuid, FGuid>> Inputs;
		TSet<TPair<FGuid, FGuid>> Outputs;

		explicit FConnectedVertices(const FMetasoundFrontendGraph& Graph)
		{
			Inputs.Reserve(Graph.Edges.Num());
			Outputs.Reserve(Graph.Edges.Num());
			for (const FMetasoundFrontendEdge& Edge : Graph.Edges)
			{
				Inputs.Add({ Edge.ToNodeID, Edge.ToVertexID });
				Outputs.Add({ Edge.FromNodeID, Edge.FromVertexID });
			}
		}

		bool Contains(const FGuid& NodeId, const FGuid& VertexId, EMetaSoundToolsetPinDirection Direction) const
		{
			const TPair<FGuid, FGuid> Key{ NodeId, VertexId };
			return Direction == EMetaSoundToolsetPinDirection::Input
				? Inputs.Contains(Key)
				: Outputs.Contains(Key);
		}
	};

	/** What a node vertex needs beyond its own name and type: where to read values and edges from. */
	struct FNodeVertexContext
	{
		const FMetaSoundFrontendDocumentBuilder& DocBuilder;
		const FConnectedVertices& Connected;
		FGuid NodeId;
		FGuid PageId;
	};

	/** A node, the page graph holding it, and the interface it actually presents. */
	struct FNodeLookup
	{
		const FMetasoundFrontendNode* Node = nullptr;
		const FMetasoundFrontendGraph* Graph = nullptr;
		const FMetasoundFrontendClass* Class = nullptr;
		const FMetasoundFrontendClassInterface* ClassInterface = nullptr;
	};

	/** False when the node is not on PageId, which is indistinguishable from it having no pins. */
	static bool LookUpNode(const FMetaSoundFrontendDocumentBuilder& DocBuilder, const FGuid& NodeId,
		const FGuid& PageId, FNodeLookup& OutLookup)
	{
		OutLookup.Node = DocBuilder.FindNode(NodeId, &PageId);
		if (!OutLookup.Node)
		{
			return false;
		}

		OutLookup.Graph = FindPageGraph(DocBuilder, PageId);
		if (!OutLookup.Graph)
		{
			return false;
		}

		// GetInterfaceForNode rather than GetDefaultInterface: a node carrying a node configuration
		// presents a different interface than its class declares by default.
		OutLookup.Class = FindClassForNode(*OutLookup.Node, DocBuilder.GetConstDocumentChecked().Dependencies);
		OutLookup.ClassInterface = OutLookup.Class ? &OutLookup.Class->GetInterfaceForNode(*OutLookup.Node) : nullptr;
		return true;
	}

	// A node's own interface carries name and type only. Access type lives on the class, matched by
	// vertex name; a vertex the class does not declare still reports its name and type. Description
	// and the class default are class facts and are read through DescribeNodeClass instead.
	template <typename ClassVertexType>
	static FMetaSoundToolsetInstancePin ProjectNodeVertex(const FMetasoundFrontendVertex& Vertex,
		const TArray<ClassVertexType>* ClassVertices, const FNodeVertexContext& Context,
		EMetaSoundToolsetPinDirection Direction)
	{
		FMetaSoundToolsetInstancePin Pin;
		Pin.Name = Vertex.Name;
		Pin.TypeName = Vertex.TypeName;

		if (ClassVertices)
		{
			const ClassVertexType* ClassVertex = ClassVertices->FindByPredicate(
				[&Vertex](const ClassVertexType& Candidate)
				{
					return Candidate.Name == Vertex.Name;
				});

			if (ClassVertex)
			{
				Pin.AccessType = ClassVertex->AccessType;
			}
		}

		// Outputs take no literal, so this only ever finds one for an input.
		if (const FMetasoundFrontendVertexLiteral* Literal = Context.DocBuilder.FindNodeInputDefault(
			Context.NodeId, Vertex.Name, &Context.PageId))
		{
			Pin.Value = Library::GetLiteralValueString(Literal->Value);
			Pin.ValueType = Library::GetLiteralType(Literal->Value);
		}

		Pin.bIsConnected = Context.Connected.Contains(Context.NodeId, Vertex.VertexID, Direction);
		return Pin;
	}

} // namespace UE::MetaSoundToolset::Private

// ---------------------------------------------------------------------------
// Registry lookups
// ---------------------------------------------------------------------------

FTopLevelAssetPath UE::MetaSoundToolset::Library::FindAssetPathForClass(
	const FMetasoundFrontendClassMetadata& Metadata)
{
	if (!FMetaSoundAssetKey::IsValidType(Metadata.GetType()))
	{
		return FTopLevelAssetPath();
	}
	return Metasound::Frontend::IMetaSoundAssetManager::GetChecked().FindAssetPath(FMetaSoundAssetKey(Metadata));
}

// ---------------------------------------------------------------------------
// Introspection
// ---------------------------------------------------------------------------

void UE::MetaSoundToolset::Library::GetNodeInstancePins(UMetaSoundBuilderBase* Builder,
	const FGuid& NodeId, const FGuid& PageId, TArray<FMetaSoundToolsetInstancePin>& OutInputs,
	TArray<FMetaSoundToolsetInstancePin>& OutOutputs)
{
	OutInputs.Reset();
	OutOutputs.Reset();
	if (!Builder || !NodeId.IsValid())
	{
		return;
	}

	const FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetConstBuilder();
	Private::FNodeLookup Lookup;
	if (!Private::LookUpNode(DocBuilder, NodeId, PageId, Lookup))
	{
		return;
	}

	const Private::FConnectedVertices Connected(*Lookup.Graph);
	const Private::FNodeVertexContext Context{ DocBuilder, Connected, NodeId, PageId };

	TArray<const FMetasoundFrontendVertex*> Inputs;
	TArray<const FMetasoundFrontendVertex*> Outputs;
	Metasound::Editor::GetNodeVerticesInDisplayOrder(DocBuilder, *Lookup.Node, Lookup.Class, PageId, Inputs, Outputs);

	OutInputs.Reserve(Inputs.Num());
	for (const FMetasoundFrontendVertex* Vertex : Inputs)
	{
		OutInputs.Add(Private::ProjectNodeVertex(*Vertex,
			Lookup.ClassInterface ? &Lookup.ClassInterface->Inputs : nullptr, Context,
			EMetaSoundToolsetPinDirection::Input));
	}

	OutOutputs.Reserve(Outputs.Num());
	for (const FMetasoundFrontendVertex* Vertex : Outputs)
	{
		OutOutputs.Add(Private::ProjectNodeVertex(*Vertex,
			Lookup.ClassInterface ? &Lookup.ClassInterface->Outputs : nullptr, Context,
			EMetaSoundToolsetPinDirection::Output));
	}
}

UE::MetaSoundToolset::FMetaSoundToolsetNodeInstance UE::MetaSoundToolset::Library::GetNodeInstance(
	UMetaSoundBuilderBase* Builder, const FMetaSoundToolsetNode& Node, const FGuid& PageId)
{
	// Through the batch projection so there is one place a node becomes an instance record.
	const TArray<FMetaSoundToolsetNodeInstance> Instances = GetNodeInstances(Builder, PageId, { Node });
	return Instances.IsEmpty() ? FMetaSoundToolsetNodeInstance() : Instances[0];
}

TArray<UE::MetaSoundToolset::FMetaSoundToolsetNodeInstance> UE::MetaSoundToolset::Library::GetNodeInstances(
	UMetaSoundBuilderBase* Builder, const FGuid& PageId, const TArray<FMetaSoundToolsetNode>& Identities)
{
	TArray<FMetaSoundToolsetNodeInstance> Results;
	if (!Builder)
	{
		return Results;
	}

	const FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetConstBuilder();
	const FMetasoundFrontendGraph* GraphPtr = Private::FindPageGraph(DocBuilder, PageId);
	if (!GraphPtr)
	{
		return Results;
	}

	// Everything a single-node projection would rescan per node is gathered once here. Done per node
	// this was a dependency walk, an edge walk and a node walk each time, so reading an N-node graph
	// cost O(N*D + N*E + N^2).
	const TArray<FMetasoundFrontendClass>& Dependencies = DocBuilder.GetConstDocumentChecked().Dependencies;
	TMap<FGuid, const FMetasoundFrontendClass*> ClassById;
	ClassById.Reserve(Dependencies.Num());
	for (const FMetasoundFrontendClass& Dependency : Dependencies)
	{
		ClassById.Add(Dependency.ID, &Dependency);
	}

	TMap<FGuid, const FMetasoundFrontendNode*> NodeById;
	TMap<FGuid, FVector2D> LocationById;
	NodeById.Reserve(GraphPtr->Nodes.Num());
	for (const FMetasoundFrontendNode& Node : GraphPtr->Nodes)
	{
		NodeById.Add(Node.GetID(), &Node);
		if (!Node.Style.Display.Locations.IsEmpty())
		{
			LocationById.Add(Node.GetID(), Node.Style.Display.Locations.CreateConstIterator()->Value);
		}
	}

	const Private::FConnectedVertices Connected(*GraphPtr);

	Results.Reserve(Identities.Num());
	for (const FMetaSoundToolsetNode& Identity : Identities)
	{
		FMetaSoundToolsetNodeInstance Instance;
		static_cast<FMetaSoundToolsetNode&>(Instance) = Identity;

		if (const FVector2D* Location = LocationById.Find(Identity.NodeId))
		{
			Instance.Position = *Location;
			Instance.bHasPosition = true;
		}

		const FMetasoundFrontendNode* const* NodePtr = NodeById.Find(Identity.NodeId);
		if (!NodePtr)
		{
			Results.Add(MoveTemp(Instance));
			continue;
		}

		const FMetasoundFrontendNode& Node = **NodePtr;
		const FMetasoundFrontendClass* const* ClassPtr = ClassById.Find(Node.ClassID);
		const FMetasoundFrontendClass* Class = ClassPtr ? *ClassPtr : nullptr;
		const FMetasoundFrontendClassInterface* ClassInterface = Class ? &Class->GetInterfaceForNode(Node) : nullptr;

		const Private::FNodeVertexContext Context{ DocBuilder, Connected, Identity.NodeId, PageId };

		TArray<const FMetasoundFrontendVertex*> Inputs;
		TArray<const FMetasoundFrontendVertex*> Outputs;
		Metasound::Editor::GetNodeVerticesInDisplayOrder(DocBuilder, Node, Class, PageId, Inputs, Outputs);

		Instance.Inputs.Reserve(Inputs.Num());
		for (const FMetasoundFrontendVertex* Vertex : Inputs)
		{
			Instance.Inputs.Add(Private::ProjectNodeVertex(*Vertex,
				ClassInterface ? &ClassInterface->Inputs : nullptr, Context,
				EMetaSoundToolsetPinDirection::Input));
		}

		Instance.Outputs.Reserve(Outputs.Num());
		for (const FMetasoundFrontendVertex* Vertex : Outputs)
		{
			Instance.Outputs.Add(Private::ProjectNodeVertex(*Vertex,
				ClassInterface ? &ClassInterface->Outputs : nullptr, Context,
				EMetaSoundToolsetPinDirection::Output));
		}

		Results.Add(MoveTemp(Instance));
	}
	return Results;
}

FMetaSoundNodeClassPins UE::MetaSoundToolset::Library::GetClassInterfaceForNode(
	UMetaSoundBuilderBase* Builder, const FGuid& NodeId, const FGuid& PageId)
{
	FMetaSoundNodeClassPins Result;
	if (!Builder || !NodeId.IsValid())
	{
		return Result;
	}

	Private::FNodeLookup Lookup;
	if (!Private::LookUpNode(Builder->GetConstBuilder(), NodeId, PageId, Lookup) || !Lookup.ClassInterface)
	{
		return Result;
	}
	return FMetaSoundNodeClassPins(*Lookup.ClassInterface);
}

TOptional<FMetasoundFrontendClass> UE::MetaSoundToolset::Library::FindHighestOfferedClass(
	const FMetasoundFrontendClassName& ClassName)
{
	TOptional<FMetasoundFrontendClass> Match = UMetaSoundEditorSubsystem::GetConstChecked().FindOrRegisterHighestClass(ClassName);

	// Search hides gated classes, so a name known from elsewhere must not get around it.
	if (Match.IsSet() && !Metasound::Frontend::IsNodeClassOffered(Match->Metadata.GetAccessFlags()))
	{
		Match.Reset();
	}
	return Match;
}

FMetasoundFrontendVersionNumber UE::MetaSoundToolset::Library::GetHighestClassVersion(
	const FMetasoundFrontendClassName& ClassName)
{
	const TOptional<FMetasoundFrontendClass> Match = FindHighestOfferedClass(ClassName);
	return Match.IsSet() ? Match->Metadata.GetVersion() : FMetasoundFrontendVersionNumber();
}

TArray<UE::MetaSoundToolset::FMetaSoundToolsetGraphMember> UE::MetaSoundToolset::Library::GetGraphInputs(
	UMetaSoundBuilderBase* Builder)
{
	TArray<FMetaSoundToolsetGraphMember> Results;
	if (!Builder)
	{
		return Results;
	}

	EMetaSoundBuilderResult NamesResult = EMetaSoundBuilderResult::Failed;
	const TArray<FName> Names = Builder->GetGraphInputNames(NamesResult);
	if (NamesResult != EMetaSoundBuilderResult::Succeeded)
	{
		return Results;
	}

	Results.Reserve(Names.Num());
	for (const FName& Name : Names)
	{
		FName DataTypeName;
		FMetaSoundBuilderNodeOutputHandle OutputHandle;
		EMetaSoundBuilderResult FindResult = EMetaSoundBuilderResult::Failed;
		Builder->FindGraphInputNode(Name, DataTypeName, OutputHandle, FindResult);
		if (FindResult != EMetaSoundBuilderResult::Succeeded)
		{
			continue;
		}

		// A graph input node exposes the input to the graph as an output pin, so the constructor flag
		// is read from that side.
		FMetaSoundToolsetGraphMember Info;
		Info.Name = Name;
		Info.DataType = DataTypeName;
		Info.bIsConstructor = Builder->GetNodeOutputIsConstructorPin(OutputHandle);
		Results.Add(MoveTemp(Info));
	}
	return Results;
}

TArray<UE::MetaSoundToolset::FMetaSoundToolsetGraphMember> UE::MetaSoundToolset::Library::GetGraphOutputs(
	UMetaSoundBuilderBase* Builder)
{
	TArray<FMetaSoundToolsetGraphMember> Results;
	if (!Builder)
	{
		return Results;
	}

	EMetaSoundBuilderResult NamesResult = EMetaSoundBuilderResult::Failed;
	const TArray<FName> Names = Builder->GetGraphOutputNames(NamesResult);
	if (NamesResult != EMetaSoundBuilderResult::Succeeded)
	{
		return Results;
	}

	Results.Reserve(Names.Num());
	for (const FName& Name : Names)
	{
		FName DataTypeName;
		FMetaSoundBuilderNodeInputHandle InputHandle;
		EMetaSoundBuilderResult FindResult = EMetaSoundBuilderResult::Failed;
		Builder->FindGraphOutputNode(Name, DataTypeName, InputHandle, FindResult);
		if (FindResult != EMetaSoundBuilderResult::Succeeded)
		{
			continue;
		}

		// Mirror of GetGraphInputs: a graph output node takes the value on an input pin.
		FMetaSoundToolsetGraphMember Info;
		Info.Name = Name;
		Info.DataType = DataTypeName;
		Info.bIsConstructor = Builder->GetNodeInputIsConstructorPin(InputHandle);
		Results.Add(MoveTemp(Info));
	}
	return Results;
}

TArray<UE::MetaSoundToolset::FMetaSoundToolsetGraphMember> UE::MetaSoundToolset::Library::GetGraphVariables(
	UMetaSoundBuilderBase* Builder, const FGuid& PageId)
{
	TArray<FMetaSoundToolsetGraphMember> Results;
	if (!Builder)
	{
		return Results;
	}

	const FMetasoundFrontendGraph* GraphPtr = Private::FindPageGraph(Builder->GetConstBuilder(), PageId);
	if (!GraphPtr)
	{
		return Results;
	}

	Results.Reserve(GraphPtr->Variables.Num());
	for (const FMetasoundFrontendVariable& Variable : GraphPtr->Variables)
	{
		FMetaSoundToolsetGraphMember Info;
		Info.Name = Variable.Name;
		Info.DataType = Variable.TypeName;
		Info.Default = GetLiteralValueString(Variable.Literal);
		Results.Add(MoveTemp(Info));
	}
	return Results;
}

TMap<FGuid, UE::MetaSoundToolset::Library::FVariableNodeBinding>
	UE::MetaSoundToolset::Library::GetVariableNodeBindings(UMetaSoundBuilderBase* Builder, const FGuid& PageId)
{
	TMap<FGuid, FVariableNodeBinding> Results;
	if (!Builder)
	{
		return Results;
	}

	const FMetasoundFrontendGraph* GraphPtr = Private::FindPageGraph(Builder->GetConstBuilder(), PageId);
	if (!GraphPtr)
	{
		return Results;
	}

	for (const FMetasoundFrontendVariable& Variable : GraphPtr->Variables)
	{
		// Declaring a variable adds an InitVariable node holding its value. It performs no access, so
		// it gets a binding with no kind rather than being left unnamed.
		if (Variable.VariableNodeID.IsValid())
		{
			Results.Add(Variable.VariableNodeID, FVariableNodeBinding{ Variable.Name });
		}
		if (Variable.MutatorNodeID.IsValid())
		{
			Results.Add(Variable.MutatorNodeID,
				FVariableNodeBinding{ Variable.Name, EMetaSoundToolsetVariableNodeKind::Set });
		}
		for (const FGuid& NodeId : Variable.AccessorNodeIDs)
		{
			Results.Add(NodeId, FVariableNodeBinding{ Variable.Name, EMetaSoundToolsetVariableNodeKind::Get });
		}
		for (const FGuid& NodeId : Variable.DeferredAccessorNodeIDs)
		{
			Results.Add(NodeId,
				FVariableNodeBinding{ Variable.Name, EMetaSoundToolsetVariableNodeKind::GetDelayed });
		}
	}
	return Results;
}

TArray<FMetasoundFrontendVersion> UE::MetaSoundToolset::Library::GetBuilderInterfaces(
	UMetaSoundBuilderBase* Builder)
{
	if (!Builder)
	{
		return {};
	}
	const FMetasoundFrontendDocument& Doc = Builder->GetConstBuilder().GetConstDocumentChecked();
	return Doc.Interfaces.Array();
}

TArray<UE::MetaSoundToolset::FMetaSoundToolsetNode> UE::MetaSoundToolset::Library::GetAllNodes(
	UMetaSoundBuilderBase* Builder, const FGuid& PageId)
{
	TArray<FMetaSoundToolsetNode> Results;
	if (!Builder)
	{
		return Results;
	}

	const FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetConstBuilder();
	const FMetasoundFrontendDocument& Document = DocBuilder.GetConstDocumentChecked();
	const FMetasoundFrontendGraph* GraphPtr = Private::FindPageGraph(DocBuilder, PageId);
	if (!GraphPtr)
	{
		return Results;
	}

	Results.Reserve(GraphPtr->Nodes.Num());
	for (const FMetasoundFrontendNode& Node : GraphPtr->Nodes)
	{
		FMetaSoundToolsetNode Listing;
		Listing.NodeId = Node.GetID();

		if (const FMetasoundFrontendClass* NodeClass = Private::FindClassForNode(Node, Document.Dependencies))
		{
			Listing.ClassName = NodeClass->Metadata.GetClassName();
			Listing.Version = NodeClass->Metadata.GetVersion();

			// Accessor, not the field: native classes keep their text in the Transient twin, so the
			// field reads empty for engine C++ nodes.
			Listing.DisplayName = NodeClass->Metadata.GetDisplayName().ToString();
			// Empty for a null path: AppendString writes nothing.
			Listing.AssetPath = FindAssetPathForClass(NodeClass->Metadata).ToString();
		}

		Results.Add(MoveTemp(Listing));
	}

	return Results;
}

TArray<UE::MetaSoundToolset::FMetaSoundToolsetConnection> UE::MetaSoundToolset::Library::GetAllEdges(
	UMetaSoundBuilderBase* Builder, const FGuid& PageId)
{
	TArray<FMetaSoundToolsetConnection> Results;
	if (!Builder)
	{
		return Results;
	}

	const FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetConstBuilder();
	const FMetasoundFrontendGraph* GraphPtr = Private::FindPageGraph(DocBuilder, PageId);
	if (!GraphPtr)
	{
		return Results;
	}

	Results.Reserve(GraphPtr->Edges.Num());
	for (const FMetasoundFrontendEdge& Edge : GraphPtr->Edges)
	{
		FMetaSoundToolsetConnection Wrapped;
		Wrapped.FromNode = Edge.FromNodeID.ToString(EGuidFormats::DigitsWithHyphens);
		Wrapped.ToNode = Edge.ToNodeID.ToString(EGuidFormats::DigitsWithHyphens);

		if (const FMetasoundFrontendNode* FromNode = DocBuilder.FindNode(Edge.FromNodeID))
		{
			if (const FMetasoundFrontendVertex* OutputVertex = FromNode->Interface.Outputs.FindByPredicate(
				[&](const FMetasoundFrontendVertex& V) { return V.VertexID == Edge.FromVertexID; }))
			{
				Wrapped.FromPin = OutputVertex->Name;
			}
		}

		if (const FMetasoundFrontendNode* ToNode = DocBuilder.FindNode(Edge.ToNodeID))
		{
			if (const FMetasoundFrontendVertex* InputVertex = ToNode->Interface.Inputs.FindByPredicate(
				[&](const FMetasoundFrontendVertex& V) { return V.VertexID == Edge.ToVertexID; }))
			{
				Wrapped.ToPin = InputVertex->Name;
			}
		}

		// Skip edges that could not be fully resolved. They indicate a stale or corrupt graph and
		// would otherwise surface as entries with empty pin names.
		if (Wrapped.FromPin.IsNone() || Wrapped.ToPin.IsNone())
		{
			continue;
		}

		Results.Add(MoveTemp(Wrapped));
	}

	return Results;
}

FMetaSoundNodeHandle UE::MetaSoundToolset::Library::FindNodeById(UMetaSoundBuilderBase* Builder,
	const FGuid& NodeId, EMetaSoundBuilderResult& OutResult)
{
	OutResult = EMetaSoundBuilderResult::Failed;
	if (!Builder)
	{
		return FMetaSoundNodeHandle{};
	}

	if (Builder->GetConstBuilder().FindNode(NodeId) == nullptr)
	{
		return FMetaSoundNodeHandle{};
	}

	OutResult = EMetaSoundBuilderResult::Succeeded;
	return FMetaSoundNodeHandle{NodeId};
}

// ---------------------------------------------------------------------------
// Node handle identity
// ---------------------------------------------------------------------------

FMetaSoundNodeHandle UE::MetaSoundToolset::Library::MakeNodeHandle(const FGuid& NodeId)
{
	return FMetaSoundNodeHandle(NodeId);
}

FGuid UE::MetaSoundToolset::Library::GetNodeHandleId(const FMetaSoundNodeHandle& Handle)
{
	return Handle.NodeID;
}

// ---------------------------------------------------------------------------
// Paged graphs
// ---------------------------------------------------------------------------

TArray<UE::MetaSoundToolset::FMetaSoundToolsetPageInfo> UE::MetaSoundToolset::Library::GetGraphPages(
	UMetaSoundBuilderBase* Builder)
{
	TArray<FMetaSoundToolsetPageInfo> Results;
	if (!Builder)
	{
		return Results;
	}

	const FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetConstBuilder();
	const FMetasoundFrontendDocument& Document = DocBuilder.GetConstDocumentChecked();
	const FGuid CurrentBuildPageID = DocBuilder.GetBuildPageID();

	const TArray<FMetasoundFrontendGraph>& Pages = Document.RootGraph.GetConstGraphPages();
	Results.Reserve(Pages.Num());
	for (const FMetasoundFrontendGraph& Page : Pages)
	{
		FMetaSoundToolsetPageInfo Entry;
		Entry.Page = GetPageName(Page.PageID);
		if (Entry.Page.IsNone())
		{
			Entry.PageId = Page.PageID.ToString(EGuidFormats::DigitsWithHyphens);
		}
		Entry.bIsBuildPage = (Page.PageID == CurrentBuildPageID);
		Results.Add(MoveTemp(Entry));
	}

	return Results;
}

FGuid UE::MetaSoundToolset::Library::GetBuildPageId(UMetaSoundBuilderBase* Builder)
{
	return Builder ? Builder->GetConstBuilder().GetBuildPageID() : FGuid();
}

bool UE::MetaSoundToolset::Library::AssetCarriesPage(UMetaSoundBuilderBase* Builder, const FGuid& PageId)
{
	return Builder
		&& Builder->GetConstBuilder().GetConstDocumentChecked().RootGraph.ContainsGraphPage(PageId);
}

FName UE::MetaSoundToolset::Library::GetPageName(const FGuid& PageId)
{
	// Not UMetaSoundSettings::GetPageName: it answers "Default" for an id it cannot find.
	const UMetaSoundSettings* Settings = GetDefault<UMetaSoundSettings>();
	if (Settings)
	{
		if (const FMetaSoundPageSettings* PageSettings = Settings->FindPageSettings(PageId))
		{
			return PageSettings->Name;
		}
	}
	return NAME_None;
}

const FGuid* UE::MetaSoundToolset::Library::FindPageIdByName(FName PageName)
{
	const UMetaSoundSettings* Settings = GetDefault<UMetaSoundSettings>();
	if (!Settings || PageName.IsNone())
	{
		return nullptr;
	}

	const FMetaSoundPageSettings* PageSettings = Settings->FindPageSettings(PageName);
	return PageSettings ? &PageSettings->UniqueId : nullptr;
}

TArray<FName> UE::MetaSoundToolset::Library::GetProjectPages()
{
	TArray<FName> Results;
	const UMetaSoundSettings* Settings = GetDefault<UMetaSoundSettings>();
	if (!Settings)
	{
		return Results;
	}

	// IteratePageSettings yields the default page first, then the project's page list in order.
	Settings->IteratePageSettings([&Results](const FMetaSoundPageSettings& PageSettings)
	{
		Results.Add(PageSettings.Name);
	});

	return Results;
}

void UE::MetaSoundToolset::Library::SetBuildPage(UMetaSoundBuilderBase* Builder, const FGuid& PageId,
	EMetaSoundBuilderResult& OutResult)
{
	OutResult = EMetaSoundBuilderResult::Failed;
	if (!Builder)
	{
		return;
	}

	// SetFocusedPageInternal leaves bSuccess false when the page already matches, reporting a no-op
	// as failure. Answer it here.
	if (Builder->GetConstBuilder().GetBuildPageID() == PageId)
	{
		OutResult = AssetCarriesPage(Builder, PageId)
			? EMetaSoundBuilderResult::Succeeded
			: EMetaSoundBuilderResult::Failed;
		return;
	}

	UMetaSoundEditorSubsystem* EditorSubsystem = GEditor
		? GEditor->GetEditorSubsystem<UMetaSoundEditorSubsystem>() : nullptr;
	if (!EditorSubsystem)
	{
		return;
	}

	// Via the editor subsystem, not DocBuilder.SetBuildPageID: it Modify()s builder, asset and any
	// open Ed graph inside a transaction, then re-registers. A raw SetBuildPageID does none of that.
	constexpr bool bOpenEditor = false;
	constexpr bool bPostTransaction = true;
	if (EditorSubsystem->SetFocusedPage(*Builder, PageId, bOpenEditor, bPostTransaction))
	{
		OutResult = EMetaSoundBuilderResult::Succeeded;
	}
}

TArray<UE::MetaSoundToolset::FMetaSoundToolsetDefaultInfo> UE::MetaSoundToolset::Library::GetGraphInputDefaults(
	UMetaSoundBuilderBase* Builder, const FGuid& PageId)
{
	TArray<FMetaSoundToolsetDefaultInfo> Results;
	if (!Builder)
	{
		return Results;
	}

	const FMetasoundFrontendDocument& Document = Builder->GetConstBuilder().GetConstDocumentChecked();
	const TArray<FMetasoundFrontendClassInput>& Inputs = Document.RootGraph.GetDefaultInterface().Inputs;
	Results.Reserve(Inputs.Num());
	for (const FMetasoundFrontendClassInput& Input : Inputs)
	{
		const FMetasoundFrontendLiteral* Literal = Input.FindConstDefault(PageId);
		if (!Literal)
		{
			continue;
		}

		FMetaSoundToolsetDefaultInfo Entry;
		Entry.Pin = Input.Name;
		Entry.Page = GetPageName(PageId);
		Entry.Value = GetLiteralValueString(*Literal);
		Entry.ValueType = GetLiteralType(*Literal);
		Results.Add(MoveTemp(Entry));
	}

	return Results;
}

void UE::MetaSoundToolset::Library::AddGraphPage(UMetaSoundBuilderBase* Builder, const FGuid& PageId,
	bool bDuplicateLastGraph, bool bSetAsBuildGraph, EMetaSoundBuilderResult& OutResult)
{
	OutResult = EMetaSoundBuilderResult::Failed;
	if (!Builder)
	{
		return;
	}

	// An arbitrary GUID would materialize a page the editor and cooker cannot reason about: no
	// name, no targeting rules.
	const UMetaSoundSettings* Settings = GetDefault<UMetaSoundSettings>();
	if (!Settings || !Settings->FindPageSettings(PageId))
	{
		return;
	}

	// FMetasoundFrontendGraphClass::AddGraphPage checkf-crashes when the page already exists.
	FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetBuilder();
	if (DocBuilder.GetConstDocumentChecked().RootGraph.ContainsGraphPage(PageId))
	{
		return;
	}

	// Added untargeted even when the caller wants it targeted: the engine's bSetAsBuildGraph switches
	// via a raw SetBuildPageID. Switching through SetBuildPage below keeps every page move undoable.
	constexpr bool bSetAsBuildGraphViaEngine = false;
	DocBuilder.AddGraphPage(PageId, bDuplicateLastGraph, bSetAsBuildGraphViaEngine);

	if (bSetAsBuildGraph)
	{
		SetBuildPage(Builder, PageId, OutResult);
		return;
	}

	OutResult = EMetaSoundBuilderResult::Succeeded;
}

void UE::MetaSoundToolset::Library::RemoveGraphPage(UMetaSoundBuilderBase* Builder, const FGuid& PageId,
	EMetaSoundBuilderResult& OutResult)
{
	OutResult = EMetaSoundBuilderResult::Failed;
	if (!Builder)
	{
		return;
	}

	// RemoveGraphPage returns true after dropping the Default page but leaves AdjacentPageID
	// invalid, which then fires an ensureAlways in SetBuildPageID.
	if (PageId == Metasound::Frontend::DefaultPageID)
	{
		return;
	}

	// Returns false on an unknown page. When the removed page is the active build page, the engine
	// swaps the build page to an adjacent entry before returning.
	FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetBuilder();
	if (DocBuilder.RemoveGraphPage(PageId))
	{
		OutResult = EMetaSoundBuilderResult::Succeeded;
	}
}

void UE::MetaSoundToolset::Library::SetGraphInputDefaultOnPage(
	UMetaSoundBuilderBase* Builder, FName InputName, const FMetasoundFrontendLiteral& Default,
	const FGuid& PageId, EMetaSoundBuilderResult& OutResult)
{
	OutResult = EMetaSoundBuilderResult::Failed;
	if (!Builder)
	{
		return;
	}

	// Without this check SetGraphInputDefault would allocate a default against a page the asset
	// does not carry, which is then never read back.
	FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetBuilder();
	if (!DocBuilder.GetConstDocumentChecked().RootGraph.ContainsGraphPage(PageId))
	{
		return;
	}

	if (DocBuilder.SetGraphInputDefault(InputName, Default, &PageId))
	{
		OutResult = EMetaSoundBuilderResult::Succeeded;
	}
}

// ---------------------------------------------------------------------------
// Values
// ---------------------------------------------------------------------------

bool UE::MetaSoundToolset::Library::AreLiteralsEqual(const FMetasoundFrontendLiteral& A,
	const FMetasoundFrontendLiteral& B)
{
	return A.IsEqual(B);
}

FString UE::MetaSoundToolset::Library::GetLiteralValueString(const FMetasoundFrontendLiteral& Literal)
{
	return Metasound::Editor::FormatLiteralValue(Literal);
}

EMetasoundFrontendLiteralType UE::MetaSoundToolset::Library::GetLiteralType(
	const FMetasoundFrontendLiteral& Literal)
{
	return Literal.GetType();
}

// ---------------------------------------------------------------------------
// Layout
// ---------------------------------------------------------------------------

bool UE::MetaSoundToolset::Library::LayoutGraph(UMetaSoundBuilderBase* Builder, int32& OutNodesPositioned)
{
	OutNodesPositioned = 0;
	// Checked before the transaction so a page without a graph, or with nothing on it, leaves no undo entry
	// and nothing dirty.
	const FMetasoundFrontendGraph* Graph = Builder ? Private::FindActivePageGraph(Builder->GetConstBuilder()) : nullptr;
	if (!Graph)
	{
		return false;
	}
	if (Graph->Nodes.IsEmpty())
	{
		return true;
	}

	// One undo step restores the previous arrangement. The asset's PostEditUndo reloads the builder and
	// refreshes an open editor.
	const FScopedTransaction Transaction(LOCTEXT("LayoutGraphTransaction", "Layout MetaSound Graph"));
	const FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetConstBuilder();
	Builder->Modify();
	DocBuilder.CastDocumentObjectChecked<UObject>().Modify();
	// The editor graph exists only once the asset editor has opened the MetaSound.
	if (UEdGraph* EditorGraph = DocBuilder.GetMetasoundAsset().GetGraph())
	{
		EditorGraph->Modify();
	}

	const TOptional<TArray<FGuid>> PositionedNodeIDs = Metasound::Editor::LayoutPage(Builder->GetBuilder(), Builder->GetBuilder().GetBuildPageID(), Metasound::Editor::EGraphLayoutMode::ArrangeAll);
	OutNodesPositioned = PositionedNodeIDs.IsSet() ? PositionedNodeIDs->Num() : 0;
	return PositionedNodeIDs.IsSet();
}

bool UE::MetaSoundToolset::Library::PlaceUnpositionedNodes(UMetaSoundBuilderBase* Builder)
{
	if (!Builder)
	{
		return false;
	}
	// Graph inputs and outputs add a node to every page, not just the build page.
	FMetaSoundFrontendDocumentBuilder& DocBuilder = Builder->GetBuilder();
	TArray<FGuid> PageIDs;
	for (const FMetasoundFrontendGraph& Graph : DocBuilder.GetConstDocumentChecked().RootGraph.GetConstGraphPages())
	{
		PageIDs.Add(Graph.PageID);
	}

	bool bPlacedAny = false;
	for (const FGuid& PageID : PageIDs)
	{
		const TOptional<TArray<FGuid>> PositionedNodeIDs = Metasound::Editor::LayoutPage(DocBuilder, PageID, Metasound::Editor::EGraphLayoutMode::Unpositioned);
		bPlacedAny |= PositionedNodeIDs.IsSet() && !PositionedNodeIDs->IsEmpty();
	}
	return bPlacedAny;
}

bool UE::MetaSoundToolset::Library::RefreshEditorGraph(UMetaSoundBuilderBase* Builder)
{
	if (!Builder || !GEditor)
	{
		return false;
	}

	UObject* OwningAsset = Builder->GetBuilder().GetMetasoundAsset().GetOwningAsset();
	if (!OwningAsset)
	{
		return false;
	}

	// Null until an asset editor opens and builds one, which is the only case with a view to sync.
	if (!Builder->GetBuilder().GetMetasoundAsset().GetGraph())
	{
		return false;
	}

	UMetaSoundEditorSubsystem* EditorSubsystem = GEditor->GetEditorSubsystem<UMetaSoundEditorSubsystem>();
	if (!EditorSubsystem)
	{
		return false;
	}

	constexpr bool bForceViewSynchronization = true;
	EditorSubsystem->RegisterGraphWithFrontend(*OwningAsset, bForceViewSynchronization);
	return true;
}

int32 UE::MetaSoundToolset::Library::GetEditorGraphNodeCount(UMetaSoundBuilderBase* Builder)
{
	if (!Builder)
	{
		return INDEX_NONE;
	}

	const UEdGraph* Graph = Builder->GetBuilder().GetMetasoundAsset().GetGraph();
	return Graph ? Graph->Nodes.Num() : INDEX_NONE;
}

#undef LOCTEXT_NAMESPACE
