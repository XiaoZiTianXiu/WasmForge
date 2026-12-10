// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslDomain.h"

#include "BlueprintDslDocs.h"
#include "BlueprintDslDomainInternal.h"
#include "BlueprintDslGraphForms.h"

#include "BlueprintDslLayout.h"
#include "BlueprintDslLower.h"
#include "BlueprintDslRaise.h"
#include "BlueprintDslShared.h"
#include "BlueprintDslSupport.h"
#include "Animation/AnimBlueprint.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphNode_Comment.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/Level.h"
#include "Engine/LevelScriptBlueprint.h"
#include "Engine/World.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "BlueprintDslOps.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"
#include "GraphDsl/DslCommentRuns.h"
#include "GraphDsl/DslForm.h"
#include "GraphDsl/DslFormatter.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/DslParser.h"
#include "GraphDsl/DslRefs.h"
#include "GraphDsl/DslValueForms.h"
#include "GraphDsl/GraphDslLayeredLayout.h"

namespace UE::GraphDsl::BlueprintDsl
{
	FBlueprintDslOps& NativeOps()
	{
		static FBlueprintDslOps Ops;
		return Ops;
	}

	UBlueprint* RequireBlueprint(UObject* Asset, FGraphDslError& OutError)
	{
		UBlueprint* Blueprint = Asset ? Cast<UBlueprint>(Asset) : nullptr;
		if (const UWorld* World = Cast<UWorld>(Asset); World && World->PersistentLevel)
		{
			// Unloaded or not yet created, the Level Blueprint is named after the map's package, as ULevel names it.
			const ULevelScriptBlueprint* LevelScript = World->PersistentLevel->GetLevelScriptBlueprint(/*bDontCreate*/ true);
			const FString LevelScriptPath = LevelScript ? LevelScript->GetPathName() : FString::Printf(TEXT("%s.%s"),
				*World->PersistentLevel->GetPathName(), *FPackageName::GetShortName(World->GetPackage()->GetFName().GetPlainNameString()));
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::BadArgs, LevelScript
				? FString::Printf(TEXT("\"%s\" is a map; its Level Blueprint is at '%s'."), *World->GetPathName(), *LevelScriptPath)
				: FString::Printf(TEXT("\"%s\" is a map that has no Level Blueprint yet. Create it in the editor with Open Level Blueprint ")
					TEXT("(the Blueprints menu of the level editor toolbar); it will then be at '%s'."), *World->GetPathName(), *LevelScriptPath));
			return nullptr;
		}
		if (const FString Reason = Asset ? UE::BlueprintDsl::GetAssetClassRefusalReason(Asset->GetClass()) : FString(); Asset && !Reason.IsEmpty())
		{
			OutError = FGraphDslError::Make(ErrorCodes::UnsupportedAssetClass, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("\"%s\" is a %s asset. %s"), *Asset->GetName(), *Asset->GetClass()->GetName(), *Reason));
			return nullptr;
		}
		if (!Blueprint)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::BadArgs,
				FString::Printf(TEXT("Asset is not a Blueprint: %s"), Asset ? *Asset->GetPathName() : TEXT("None")));
			return nullptr;
		}
		if (!UE::BlueprintDsl::IsServedBlueprintClass(Blueprint->GetClass()))
		{
			OutError = FGraphDslError::Make(ErrorCodes::UnsupportedAssetClass, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("\"%s\" assets are not supported by the blueprint domain; supported: %s."),
				*Blueprint->GetClass()->GetName(), *FString::Join(UE::BlueprintDsl::GetServedBlueprintClassDisplayNames(), TEXT(", "))));
			return nullptr;
		}
		if (Blueprint->IsA<ULevelScriptBlueprint>() && !UE::BlueprintDsl::IsLevelOpenInEditor(Blueprint->GetTypedOuter<ULevel>()))
		{
			OutError = FGraphDslError::Make(ErrorCodes::LevelNotOpen, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("\"%s\" belongs to a level that isn't open in the editor; open the map first."),
				*Blueprint->GetName()));
			return nullptr;
		}
		return Blueprint;
	}

	namespace
	{
		/** The refusal for a graph of Blueprint named Name that is not one of Infos: a macro graph, a graph nested in another
		 *  graph, or a script graph left out of the graph list. False if every graph with that name is in Infos. */
		bool FindUnsupportedGraphMessage(const UBlueprint& Blueprint, const TArray<FBlueprintDslGraphInfo>& Infos,
			const FString& Name, FString& OutMessage)
		{
			const auto IsListed = [&Infos](const UEdGraph* Graph)
			{
				return Infos.ContainsByPredicate([Graph](const FBlueprintDslGraphInfo& Info) { return Info.Graph == Graph; });
			};
			TArray<FString> Listed;
			for (const FBlueprintDslGraphInfo& Info : Infos)
			{
				Listed.Add(Names::EncodeScopeSegment(Info.Name));
			}
			TArray<UEdGraph*> Graphs;
			Blueprint.GetAllGraphs(Graphs);
			for (const UEdGraph* Graph : Graphs)
			{
				if (!Graph || !Names::EqualsNoCase(Graph->GetName(), Name) || IsListed(Graph))
				{
					continue;
				}
				if (Blueprint.MacroGraphs.Contains(Graph))
				{
					OutMessage = FString::Printf(TEXT("Graph \"%s\" is a macro graph; macro graphs have no Graph DSL representation. Graphs it has: %s"),
						*Graph->GetName(), *NameListText(Listed));
					return true;
				}
				if (Blueprint.DelegateSignatureGraphs.Contains(Graph))
				{
					OutMessage = FString::Printf(TEXT("Graph \"%s\" is an event dispatcher's signature, which has no Graph DSL representation. Graphs it has: %s"),
						*Graph->GetName(), *NameListText(Listed));
					return true;
				}
				const UEdGraph* Parent = Graph->GetTypedOuter<UEdGraph>();
				while (Parent && !IsListed(Parent) && Parent->GetTypedOuter<UEdGraph>())
				{
					Parent = Parent->GetTypedOuter<UEdGraph>();
				}
				if (Parent)
				{
					OutMessage = FString::Printf(TEXT("Graph \"%s\" is nested inside graph \"%s\" and has no Graph DSL scope of its own; scope \"%s\" instead."),
						*Graph->GetName(), *Parent->GetName(), *Names::EncodeScopeSegment(Parent->GetName()));
					return true;
				}
				OutMessage = FString::Printf(TEXT("Graph \"%s\" is not one of the graphs the Graph DSL reads and writes. Graphs it has: %s"),
					*Graph->GetName(), *NameListText(Listed));
				return true;
			}
			return false;
		}
	}

	bool ResolveScope(FBlueprintDslOps& Ops, UObject* Asset, const FString& Scope,
		TArray<TPair<UEdGraph*, FString>>& OutTargets, FGraphDslError& OutError)
	{
		const TArray<FBlueprintDslGraphInfo> Infos = Ops.GetGraphInfos(Asset);
		if (Scope.IsEmpty())
		{
			for (const FBlueprintDslGraphInfo& Info : Infos)
			{
				OutTargets.Emplace(ToRawPtr(Info.Graph), FString());
			}
			return true;
		}
		const TArray<FString> Segments = Names::SplitScopeSegments(Scope);
		if (Segments.Num() > 2)
		{
			OutError = FGraphDslError::Make(ErrorCodes::MalformedScope, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("Scope \"%s\" has too many segments; use \"\", \"GraphName\", or \"GraphName/EntryName\"."), *Scope));
			return false;
		}
		UEdGraph* Graph = nullptr;
		for (const FBlueprintDslGraphInfo& Info : Infos)
		{
			if (Names::EqualsNoCase(Info.Name, Segments[0]))
			{
				Graph = Info.Graph;
				break;
			}
		}
		const UBlueprint* Blueprint = Cast<UBlueprint>(Asset);
		if (!Graph && Blueprint)
		{
			for (const UEdGraph* TopLevel : UE::BlueprintDsl::GetTopLevelGraphs(*Blueprint))
			{
				if (Names::EqualsNoCase(TopLevel->GetName(), Segments[0]) && !UE::BlueprintDsl::HasServedGraphSchema(*TopLevel))
				{
					OutError = FGraphDslError::Make(ErrorCodes::UnsupportedGraph, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("Graph \"%s\" isn't a Blueprint script graph (schema %s) and has no Graph DSL representation."),
						*TopLevel->GetName(), TopLevel->Schema ? *TopLevel->Schema->GetName() : TEXT("None")));
					return false;
				}
			}
		}
		if (!Graph && Blueprint && UE::BlueprintDsl::IsWidgetDesignerName(*Blueprint, Segments[0]))
		{
			OutError = FGraphDslError::Make(ErrorCodes::WidgetDesignerUnsupported, EGraphDslErrorKind::BadArgs,
				WidgetDesignerRefusalMessage(Segments[0]));
			return false;
		}
		FString UnsupportedMessage;
		if (!Graph && Blueprint && FindUnsupportedGraphMessage(*Blueprint, Infos, Segments[0], UnsupportedMessage))
		{
			OutError = FGraphDslError::Make(ErrorCodes::UnsupportedGraph, EGraphDslErrorKind::BadArgs, UnsupportedMessage);
			return false;
		}
		if (!Graph)
		{
			// List scope-ready spellings, so names containing '/' arrive pre-encoded.
			TArray<FString> Available;
			for (const FBlueprintDslGraphInfo& Info : Infos)
			{
				Available.Add(Names::EncodeScopeSegment(Info.Name));
			}
			OutError = FGraphDslError::Make(ErrorCodes::UnknownScopeSegment, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("No graph named \"%s\" in this Blueprint. Available: %s"), *Segments[0], *NameListText(Available)));
			return false;
		}
		OutTargets.Emplace(Graph, Segments.Num() == 2 ? Segments[1] : FString());
		return true;
	}

	FBlueprintDslOps* GranularOps(UObject* Asset)
	{
		FGraphDslError Discard;
		return RequireBlueprint(Asset, Discard) && !FBlueprintDslDomain::Get().FindMutationRefusal(Asset) ? &NativeOps() : nullptr;
	}

	namespace
	{
		// Raise each graph selected by the scope, preserving graph order.
		bool RaiseBlueprintForms(UObject* Asset, const FString& Scope, TArray<FDslForm>& OutForms, FGraphDslError& OutError)
		{
			check(IsInGameThread());

			FBlueprintDslOps* Ops = &NativeOps();
			if (!RequireBlueprint(Asset, OutError))
			{
				return false;
			}
			TArray<TPair<UEdGraph*, FString>> Targets;
			if (!ResolveScope(*Ops, Asset, Scope, Targets, OutError))
			{
				return false;
			}
			OutForms.Reset();
			// A multi-graph read reports every broken graph under the first error kind.
			FGraphDslError Combined;
			bool bAnyFailed = false;
			for (const TPair<UEdGraph*, FString>& Target : Targets)
			{
				FBlueprintDslRaise::FSetup Setup;
				Setup.Ops = Ops;
				Setup.Graph = Target.Key;
				Setup.bWithTypePins = true;
				Setup.bWithCommentBoxes = true;
				Setup.bWithCreateDelegate = true;
				FBlueprintDslRaise Raiser(Setup);
				TArray<FDslForm> GraphForms;
				FGraphDslError GraphError;
				if (!Raiser.Raise(Target.Value, /*bAllowUnresolved*/ false, GraphForms, GraphError))
				{
					if (Targets.Num() == 1)
					{
						OutError = MoveTemp(GraphError);
						return false;
					}
					if (!bAnyFailed)
					{
						Combined.Kind = GraphError.Kind;
					}
					bAnyFailed = true;
					const FString GraphName = Target.Key ? Target.Key->GetName() : FString();
					for (FGraphDslErrorItem& Item : GraphError.Items)
					{
						if (Item.Context.IsEmpty())
						{
							Item.Context = GraphName;
						}
						Combined.Items.Add(MoveTemp(Item));
					}
					continue;
				}
				OutForms.Append(MoveTemp(GraphForms));
			}
			if (bAnyFailed)
			{
				OutError = MoveTemp(Combined);
				return false;
			}
			return true;
		}
	}

	FBlueprintDslDomain::FBlueprintDslDomain()
	{
		Info.DomainName = TEXT("blueprint");
		Info.AssetClasses = UE::BlueprintDsl::GetServedBlueprintClasses();
		// Entries are keyed by head and name; statement-body edits require a full rebuild.
		Info.ContainerHeads = { TEXT("event"), TEXT("fn"), MacroHead, CollapsedHead };
		Info.Vocabulary = { TEXT("event"), TEXT("fn"), MacroHead, CollapsedHead };
		Info.MetaKeywords = Meta::Keywords();
		Info.AcceptedCoreMetaKeywords = { TEXT("pos"), TEXT("pinned") };
		Info.bExecStatementBodies = true;
		// A changed entry keeps the nodes of the statements it keeps; see LowerEntryMatched.
		Info.bStatementMatching = true;
		// (`Timeline|Name` :!delete) and the other anchored kinds remove the node they name; see ProcessAnchorDelete.
		Info.bStatementDeleteForms = true;
		Info.DialectDocs = UsageDocs();
		// Blueprint layout handles execution flow and authored :!pos values.
		Info.bDomainOwnsLayout = true;

		ChangeTracker.Subscribe = [this](UBlueprint& Blueprint)
		{
			FBpChangeHandles Handles;
			Handles.Changed = Blueprint.OnChanged().AddRaw(this, &FBlueprintDslDomain::OnBlueprintEvent);
			Handles.Compiled = Blueprint.OnCompiled().AddRaw(this, &FBlueprintDslDomain::OnBlueprintEvent);
			return Handles;
		};
		ChangeTracker.Unsubscribe = [](UBlueprint& Blueprint, const FBpChangeHandles& Handles)
		{
			Blueprint.OnChanged().Remove(Handles.Changed);
			Blueprint.OnCompiled().Remove(Handles.Compiled);
		};
	}

	const FGraphDslDomainInfo& FBlueprintDslDomain::GetInfo() const
	{
		return Info;
	}

	FBlueprintDslDomain& FBlueprintDslDomain::Get()
	{
		static FBlueprintDslDomain Domain;
		return Domain;
	}

	bool FBlueprintDslDomain::Raise(UObject* Asset, const FString& Scope, TArray<FDslForm>& OutForms, FGraphDslError& OutError)
	{
		// Raising probes pin sets with a net-zero mutation; a read must not stale other sessions on the asset.
		TGuardValue<bool> SuppressTracking(bSuppressChangeTracking, true);
		return RaiseBlueprintForms(Asset, Scope, OutForms, OutError);
	}

	bool FBlueprintDslDomain::Lower(UObject* Asset, const FString& Scope, const TArray<FDslForm>& Forms, TArray<FString>& OutWarnings, FGraphDslError& OutError)
	{
		if (const FGraphDslError* Refusal = FindMutationRefusal(Asset))
		{
			OutError = *Refusal;
			return false;
		}
		return LowerBlueprintForms(Asset, Scope, Forms, OutWarnings, OutError);
	}

	EGraphDslOpResult FBlueprintDslDomain::LowerEntry(UObject* Asset, const FGraphDslOpContext& Ctx, const FDslForm& EntryForm, TArray<FString>& OutWarnings, FGraphDslError& OutError)
	{
		if (const FGraphDslError* Refusal = FindMutationRefusal(Asset))
		{
			OutError = *Refusal;
			return EGraphDslOpResult::Failed;
		}
		switch (LowerEntryBlueprintForms(Asset, Ctx.Scope, Ctx.Entry, EntryForm, OutWarnings, OutError))
		{
		case EBpLowerEntryStatus::Succeeded:
			return EGraphDslOpResult::Succeeded;
		case EBpLowerEntryStatus::Failed:
			return EGraphDslOpResult::Failed;
		default:
			return EGraphDslOpResult::NotImplemented;
		}
	}

	// Lowering

	namespace
	{
		bool EntryFormsOf(const TArray<FDslForm>& Forms, TArray<Forms::FDslDocument>& OutEntries, FGraphDslError& OutError)
		{
			// An event the editor lets a graph hold more than once may repeat; each occurrence is its own node.
			return Forms::PartitionDocuments(Forms, { TEXT("event"), TEXT("fn"), MacroHead, CollapsedHead },
				[](const FString& Head, const FString& Name)
				{
					return Head.Equals(TEXT("event"), ESearchCase::CaseSensitive) && IsRepeatableEntryLabel(Name);
				},
				OutEntries, OutError);
		}

		TArray<FString> EntryLabelsIn(FBlueprintDslOps& Ops, UEdGraph* Graph)
		{
			TArray<FString> Labels;
			for (UEdGraphNode* Node : Ops.GetNodes(Graph))
			{
				const FBlueprintDslNodeInfo Info = Ops.GetNodeInfo(Node);
				if (IsEntryNode(Info))
				{
					Labels.Add(EntryLabelFor(Info));
				}
			}
			return Labels;
		}

		// The labels of Graph's events, leaving out a macro's or collapsed graph's entry tunnel, which only its own head names.
		TArray<FString> EventLabelsIn(FBlueprintDslOps& Ops, UEdGraph* Graph)
		{
			TArray<FString> Labels;
			for (UEdGraphNode* Node : Ops.GetNodes(Graph))
			{
				const FBlueprintDslNodeInfo Info = Ops.GetNodeInfo(Node);
				if (IsEntryNode(Info) && !IsTunnelEntryInfo(Info))
				{
					Labels.Add(EntryLabelFor(Info));
				}
			}
			return Labels;
		}
	}

	UEdGraph* FindEntryGraphIn(FBlueprintDslOps& Ops, const TArray<FBlueprintDslGraphInfo>& Infos, const FString& EntryName)
	{
		for (const FBlueprintDslGraphInfo& Info : Infos)
		{
			for (const FString& Label : EntryLabelsIn(Ops, Info.Graph))
			{
				if (Names::EqualsNoCase(Label, EntryName))
				{
					return Info.Graph;
				}
			}
		}
		return nullptr;
	}

	UEdGraph* FindFunctionGraphIn(FBlueprintDslOps& Ops, const TArray<FBlueprintDslGraphInfo>& Infos, const FString& FnName)
	{
		for (const FBlueprintDslGraphInfo& Info : Infos)
		{
			if (Info.bFunctionGraph && Names::EqualsNoCase(Info.Name, FnName))
			{
				return Info.Graph;
			}
		}
		for (const FBlueprintDslGraphInfo& Info : Infos)
		{
			if (Info.bFunctionGraph)
			{
				for (const FString& Label : EntryLabelsIn(Ops, Info.Graph))
				{
					if (Names::EqualsNoCase(Label, FnName))
					{
						return Info.Graph;
					}
				}
			}
		}
		return nullptr;
	}

	namespace
	{
		// The macro or collapsed graph a (macro ...) or (collapsed ...) entry names; null with OutError set when there is none.
		UEdGraph* FindTunnelGraphIn(const TArray<FBlueprintDslGraphInfo>& Infos, const Forms::FDslDocument& Entry, FGraphDslError& OutError)
		{
			const bool bMacro = Entry.Head.Equals(MacroHead, ESearchCase::CaseSensitive);
			TArray<FString> Available;
			for (const FBlueprintDslGraphInfo& Info : Infos)
			{
				if (bMacro ? Info.bMacroGraph : Info.bCollapsedGraph)
				{
					if (Names::EqualsNoCase(Info.Name, Entry.Name))
					{
						return Info.Graph;
					}
					Available.Add(Info.Name);
				}
			}
			const TCHAR* What = bMacro ? TEXT("macro") : TEXT("collapsed graph");
			OutError = FGraphDslError::Make(ErrorCodes::TunnelGraphMissing, EGraphDslErrorKind::ApplyFailed, FString::Printf(
				TEXT("(%s %s ...): this Blueprint has no %s named \"%s\"; create it in the Blueprint editor first. Available: %s"),
				*Entry.Head, *Entry.Name, What, *Entry.Name, *NameListText(Available)), Entry.Name, Entry.Form->Line);
			return nullptr;
		}

		/** The refusal for an fn entry that names a macro or collapsed graph, by name or by the graph its scope selects:
		 *  those graphs read and write under their own heads. False if the graph is neither. */
		bool FindFnOnTunnelGraphMessage(const TArray<FBlueprintDslGraphInfo>& Infos, const UEdGraph* ScopeGraph, const FString& Name,
			FString& OutMessage)
		{
			for (const FBlueprintDslGraphInfo& Info : Infos)
			{
				const bool bNamed = ScopeGraph ? Info.Graph == ScopeGraph : Names::EqualsNoCase(Info.Name, Name);
				if (bNamed && (Info.bMacroGraph || Info.bCollapsedGraph))
				{
					OutMessage = FString::Printf(TEXT("Graph \"%s\" is a %s, not a function graph; write its entry as (%s `%s` ...)."),
						*Info.Name, Info.bMacroGraph ? TEXT("macro graph") : TEXT("collapsed graph"),
						Info.bMacroGraph ? MacroHead : CollapsedHead, *Info.Name);
					return true;
				}
			}
			return false;
		}

		FString TargetGraphNamesRepr(const TArray<FBlueprintDslGraphInfo>& Infos)
		{
			TArray<FString> Names;
			for (const FBlueprintDslGraphInfo& Info : Infos)
			{
				Names.Add(Info.Name);
			}
			return NameListText(Names);
		}
	}

	UEdGraphNode* EntryNodeByLabel(FBlueprintDslOps& Ops, UEdGraph* Graph, const FString& Label)
	{
		for (UEdGraphNode* Node : Ops.GetNodes(Graph))
		{
			const FBlueprintDslNodeInfo Info = Ops.GetNodeInfo(Node);
			if (IsEntryNode(Info) && Names::EqualsNoCase(EntryLabelFor(Info), Label))
			{
				return Node;
			}
		}
		return nullptr;
	}

	namespace
	{
		// Every entry node of Graph that Label names, in read order; more than one only for a repeatable label.
		TArray<UEdGraphNode*> EntryNodesByLabel(FBlueprintDslOps& Ops, UEdGraph* Graph, const FString& Label)
		{
			TArray<UEdGraphNode*> Matches;
			TMap<const UEdGraphNode*, FIntPoint> Positions;
			for (UEdGraphNode* Node : Ops.GetNodes(Graph))
			{
				const FBlueprintDslNodeInfo Info = Ops.GetNodeInfo(Node);
				if (IsEntryNode(Info) && Names::EqualsNoCase(EntryLabelFor(Info), Label))
				{
					Matches.Add(Node);
					Positions.Add(Node, Info.Position);
				}
			}
			SortEntryNodesInReadOrder(Matches, [&Positions](const UEdGraphNode* Node) { return Positions.FindChecked(Node); });
			return Matches;
		}
	}

	namespace
	{
		// Order written entries by text, then untouched entries by position and label.
		TArray<UEdGraphNode*> EntryNodesInBandOrder(FBlueprintDslOps& Ops, UEdGraph* Graph, const TArray<UEdGraphNode*>& WrittenNodes)
		{
			TArray<TPair<FString, UEdGraphNode*>> Kept; // Lowercase label and node of each entry the write did not name.
			TSet<UEdGraphNode*> Live;
			for (UEdGraphNode* Node : Ops.GetNodes(Graph))
			{
				const FBlueprintDslNodeInfo Info = Ops.GetNodeInfo(Node);
				if (IsEntryNode(Info))
				{
					Live.Add(Node);
					if (!WrittenNodes.Contains(Node))
					{
						Kept.Emplace(EntryLabelFor(Info).ToLower(), Node);
					}
				}
			}
			// A written node a later step of the write removed has no band.
			TArray<UEdGraphNode*> Ordered = WrittenNodes.FilterByPredicate([&Live](UEdGraphNode* Node) { return Live.Contains(Node); });
			TMap<UEdGraphNode*, FIntPoint> KeptPos;
			for (const TPair<FString, UEdGraphNode*>& Pair : Kept)
			{
				KeptPos.Add(Pair.Value, Ops.GetNodeInfo(Pair.Value).Position);
			}
			Kept.StableSort([&KeptPos](const TPair<FString, UEdGraphNode*>& A, const TPair<FString, UEdGraphNode*>& B)
			{
				const FIntPoint PosA = KeptPos.FindChecked(A.Value);
				const FIntPoint PosB = KeptPos.FindChecked(B.Value);
				if (PosA.Y != PosB.Y)
				{
					return PosA.Y < PosB.Y;
				}
				if (PosA.X != PosB.X)
				{
					return PosA.X < PosB.X;
				}
				return FPlatformString::Strcmp(*A.Key, *B.Key) < 0;
			});
			for (const TPair<FString, UEdGraphNode*>& Pair : Kept)
			{
				Ordered.Add(Pair.Value);
			}
			return Ordered;
		}

		// Preserve an entry's position, or place a new entry below existing content.
		FIntPoint EntryRebuildAnchor(FBlueprintDslOps& Ops, UEdGraph* Graph, const FString& EntryName)
		{
			if (UEdGraphNode* Node = EntryNodeByLabel(Ops, Graph, EntryName))
			{
				return Ops.GetNodeInfo(Node).Position;
			}
			TOptional<int32> MaxY;
			for (UEdGraphNode* Other : Ops.GetNodes(Graph))
			{
				const int32 Y = Ops.GetNodeInfo(Other).Position.Y;
				MaxY = MaxY.IsSet() ? FMath::Max(MaxY.GetValue(), Y) : Y;
			}
			return MaxY.IsSet() ? FIntPoint(0, MaxY.GetValue() + 600) : FIntPoint(0, 0);
		}

		// Compiling can reset component-bound event positions, which also changes entry order.
		TArray<TPair<UEdGraphNode*, FIntPoint>> SnapshotEntryPositions(FBlueprintDslOps& Ops, UObject* Asset)
		{
			TArray<TPair<UEdGraphNode*, FIntPoint>> Snapshot;
			for (const FBlueprintDslGraphInfo& Info : Ops.GetGraphInfos(Asset))
			{
				for (UEdGraphNode* Node : Ops.GetNodes(Info.Graph))
				{
					const FBlueprintDslNodeInfo NodeInfo = Ops.GetNodeInfo(Node);
					if (IsEntryNode(NodeInfo))
					{
						Snapshot.Emplace(Node, NodeInfo.Position);
					}
				}
			}
			return Snapshot;
		}

		// Ignore entries deleted after the snapshot.
		void RestoreNodePositions(const TArray<TPair<UEdGraphNode*, FIntPoint>>& Snapshot)
		{
			for (const TPair<UEdGraphNode*, FIntPoint>& Restore : Snapshot)
			{
				if (IsValid(Restore.Key))
				{
					Restore.Key->Modify();
					Restore.Key->NodePosX = Restore.Value.X;
					Restore.Key->NodePosY = Restore.Value.Y;
				}
			}
		}

		// Compile without changing entry positions.
		FBlueprintDslCompileResult CompileKeepingEntryPositions(FBlueprintDslOps& Ops, UObject* Asset)
		{
			const TArray<TPair<UEdGraphNode*, FIntPoint>> Snapshot = SnapshotEntryPositions(Ops, Asset);
			const FBlueprintDslCompileResult Result = Ops.CompileBlueprint(Asset);
			RestoreNodePositions(Snapshot);
			return Result;
		}

		// A function graph's signature as its entry and result nodes declare it, "(params <Name>: <Type>, ...) (returns ...)".
		FString FunctionGraphSignature(const UEdGraph& Graph)
		{
			TArray<UK2Node_FunctionEntry*> Entries;
			Graph.GetNodesOfClass(Entries);
			TArray<UK2Node_FunctionResult*> Results;
			Graph.GetNodesOfClass(Results);
			auto Describe = [](const UK2Node_EditablePinBase* Node)
			{
				TArray<FString> Items;
				for (const TSharedPtr<FUserPinInfo>& Pin : Node ? Node->UserDefinedPins : TArray<TSharedPtr<FUserPinInfo>>())
				{
					if (Pin.IsValid())
					{
						Items.Add(FString::Printf(TEXT("%s: %s"), *Pin->PinName.ToString(), *UEdGraphSchema_K2::TypeToText(Pin->PinType).ToString()));
					}
				}
				return FString::Join(Items, TEXT(", "));
			};
			return FString::Printf(TEXT("(params %s) (returns %s)"),
				*Describe(Entries.IsEmpty() ? nullptr : Entries[0]), *Describe(Results.IsEmpty() ? nullptr : Results[0]));
		}

		// The function graphs of Blueprint that designer bindings call, with their signatures now.
		TArray<FBpMutationScratch::FBoundSignature> CaptureBoundSignatures(FBlueprintDslOps& Ops, UBlueprint& Blueprint)
		{
			TArray<FBpMutationScratch::FBoundSignature> Bound;
			for (const FBlueprintDslGraphInfo& Info : Ops.GetGraphInfos(&Blueprint))
			{
				if (!Info.bFunctionGraph || !Info.Graph)
				{
					continue;
				}
				const TArray<FString> Bindings = UE::BlueprintDsl::GetDesignerBindingsOf(Blueprint, *Info.Graph);
				if (!Bindings.IsEmpty())
				{
					Bound.Add({ Info.Graph, Info.Graph->GetName(), FString::Join(Bindings, TEXT(", ")), FunctionGraphSignature(*Info.Graph) });
				}
			}
			return Bound;
		}

		struct FLowerJob
		{
			UEdGraph* Graph = nullptr;
			TArray<FDslForm> Forms;
			FString EntryName;
			// Set for a statement-aligned entry rewrite, which keeps every held node where it is.
			const FBpStatementClaims* Claims = nullptr;
		};

		// Lower each graph, restore entry positions, and apply layout. Layout failures warn.
		bool RunLower(FBlueprintDslOps& Ops, UObject* Asset, const TArray<FBlueprintDslGraphInfo>& Infos,
			const TArray<FLowerJob>& Plan, TArray<FString>& OutWarnings, FGraphDslError& OutError,
			bool* bOutScopedEntryOverlap = nullptr, TArray<UEdGraphNode*>* OutCreated = nullptr)
		{
			/** Every graph of the plan is recorded first, so a collapsed node's delete sees a later job's graph too. The
			 *  mutation keeps the set across the per-entry lowers of one Edit; a direct call outside one keeps its own. */
			TSet<FString> LocalWrittenGraphPaths;
			TSet<FString>* MutationWrittenGraphPaths = FBlueprintDslDomain::Get().FindWrittenGraphPaths(Asset);
			TSet<FString>& WrittenGraphPaths = MutationWrittenGraphPaths ? *MutationWrittenGraphPaths : LocalWrittenGraphPaths;
			for (const FLowerJob& Job : Plan)
			{
				WrittenGraphPaths.Add(Job.Graph->GetPathName());
			}
			// Lowering may compile and reset entries that are not part of this write.
			const TArray<TPair<UEdGraphNode*, FIntPoint>> EntrySnapshot = SnapshotEntryPositions(Ops, Asset);
			// Each free-standing box the graphs hold before the write, with its entry and its offset from it, so it moves with that entry.
			struct FHeldFreeBox
			{
				UEdGraphNode* Box = nullptr;
				UEdGraphNode* Entry = nullptr;
				FIntPoint Offset;
			};
			TArray<FHeldFreeBox> HeldFreeBoxes;
			for (const FLowerJob& Job : Plan)
			{
				const TArray<UEdGraphNode*> GraphNodes = Ops.GetNodes(Job.Graph);
				const TArray<UEdGraphNode*> BodyEntries = FreeCommentBoxEntries(Ops, Job.Graph);
				for (UEdGraphNode* Box : Ops.ListCommentBoxes(Job.Graph))
				{
					UEdGraphNode* Owner = IsFreeCommentBox(Box, GraphNodes) ? FreeCommentBoxEntry(Box, BodyEntries) : nullptr;
					if (Owner && Job.Claims == nullptr)
					{
						HeldFreeBoxes.Add({ Box, Owner, FIntPoint(Box->NodePosX - Owner->NodePosX, Box->NodePosY - Owner->NodePosY) });
					}
				}
			}

			struct FLayoutJob
			{
				UEdGraph* Graph = nullptr;
				// The entry node each written form took, in text order.
				TArray<UEdGraphNode*> Written;
				TSet<FString> Pinned;
				FString EntryName;
				TOptional<FIntPoint> Anchor;
			};
			/** A body may call a function or event that another graph of the same document declares, so
			 *  every job's entries and signatures exist before the first body lowers. */
			if (Plan.Num() > 1)
			{
				for (const FLowerJob& Job : Plan)
				{
					FBlueprintDslLower::FSetup Setup;
					Setup.Ops = &Ops;
					Setup.Graph = Job.Graph;
					Setup.bWithDeleteNode = true;
					Setup.bDeclareOnly = true;
					FBlueprintDslLower Declare(Setup);
					if (!Declare.LowerForms(Job.Forms, Job.EntryName, OutError))
					{
						return false;
					}
				}
			}
			TArray<TPair<UEdGraphNode*, FIntPoint>> Placed;
			TArray<FLayoutJob> LayoutJobs;
			// Free-standing boxes with their entries, placed once the entries have their final positions.
			TArray<TPair<UEdGraphNode*, UEdGraphNode*>> FreeBoxes;
			for (const FLowerJob& Job : Plan)
			{
				FLayoutJob LayoutJob;
				LayoutJob.Graph = Job.Graph;
				LayoutJob.EntryName = Job.EntryName;
				if (!Job.EntryName.IsEmpty())
				{
					LayoutJob.Anchor = EntryRebuildAnchor(Ops, Job.Graph, Job.EntryName);
				}
				FBlueprintDslLower::FSetup Setup;
				Setup.Ops = &Ops;
				Setup.Graph = Job.Graph;
				Setup.bWithDeleteNode = true;
				Setup.bWithCommentBoxes = true;
				Setup.bWithNotes = true;
				Setup.bWithPurity = true;
				Setup.bWithGrowPin = true;
				Setup.bWithCreateDelegate = true;
				Setup.StatementClaims = Job.Claims;
				Setup.WrittenGraphPaths = &WrittenGraphPaths;
				const TArray<UEdGraphNode*> NodesBefore = ObjectPtrDecay(Job.Graph->Nodes);
				FBlueprintDslLower Lower(Setup);
				if (!Lower.LowerForms(Job.Forms, Job.EntryName, OutError))
				{
					if (bOutScopedEntryOverlap != nullptr)
					{
						*bOutScopedEntryOverlap = Lower.bScopedEntryOverlap;
					}
					return false;
				}
				OutWarnings.Append(Lower.Warnings);
				Placed.Append(Lower.PlacedEntries);
				FreeBoxes.Append(Lower.FreeBoxes);
				for (const TPair<UEdGraphNode*, FIntPoint>& Entry : Lower.PlacedEntries)
				{
					LayoutJob.Written.Add(Entry.Key);
				}
				LayoutJob.Pinned = Lower.AuthoredPosPaths;
				// What the text does not show keeps its place.
				LayoutJob.Pinned.Append(Lower.UnreadPaths);
				if (Job.Claims != nullptr)
				{
					// Held nodes stay where they are; the caller places the created ones beside their neighbours, except where the text authors a position.
					if (OutCreated != nullptr)
					{
						for (UEdGraphNode* Node : Job.Graph->Nodes)
						{
							if (Node && !NodesBefore.Contains(Node) && !Lower.AuthoredPosPaths.Contains(Node->GetPathName())
								&& !Lower.FreeBoxes.ContainsByPredicate([Node](const TPair<UEdGraphNode*, UEdGraphNode*>& Free) { return Free.Key == Node; }))
							{
								OutCreated->Add(Node);
							}
						}
					}
					continue;
				}
				LayoutJobs.Add(MoveTemp(LayoutJob));
			}

			// Written entry positions override their snapshotted positions.
			RestoreNodePositions(EntrySnapshot);
			RestoreNodePositions(Placed);

			for (const FLayoutJob& Job : LayoutJobs)
			{
				const FString GraphName = Job.Graph->GetName();
				FString LayoutError;
				if (!Job.EntryName.IsEmpty())
				{
					// Entry rebuilds preserve sibling geometry.
					UEdGraphNode* EntryNode = EntryNodeByLabel(Ops, Job.Graph, Job.EntryName);
					if (EntryNode)
					{
						if (!LayoutGraph(Ops, Job.Graph, { EntryNode }, Job.Pinned, EntryNode, Job.Anchor, LayoutError))
						{
							OutWarnings.Add(FString::Printf(
								TEXT("auto-layout skipped for graph \"%s\": %s"), *GraphName, *LayoutError));
						}
					}
					else
					{
						OutWarnings.Add(FString::Printf(
							TEXT("auto-layout skipped for graph \"%s\": entry \"%s\" not found after the rebuild"),
							*GraphName, *Job.EntryName));
					}
				}
				else
				{
					const TArray<UEdGraphNode*> BandOrder = EntryNodesInBandOrder(Ops, Job.Graph, Job.Written);
					if (!LayoutGraph(Ops, Job.Graph, BandOrder, Job.Pinned, nullptr, TOptional<FIntPoint>(), LayoutError))
					{
						OutWarnings.Add(FString::Printf(
							TEXT("auto-layout skipped for graph \"%s\": %s"), *GraphName, *LayoutError));
					}
				}
			}

			// A box the write kept moves with its entry, which the layout may have moved, so it stays that entry's.
			for (const FHeldFreeBox& Held : HeldFreeBoxes)
			{
				UEdGraph* Graph = Held.Box->GetGraph();
				const FIntPoint Moved(Held.Entry->NodePosX + Held.Offset.X, Held.Entry->NodePosY + Held.Offset.Y);
				if (Graph && Graph->Nodes.Contains(Held.Box) && Graph->Nodes.Contains(Held.Entry)
					&& (Held.Box->NodePosX != Moved.X || Held.Box->NodePosY != Moved.Y))
				{
					Held.Box->Modify();
					Held.Box->NodePosX = Moved.X;
					Held.Box->NodePosY = Moved.Y;
				}
			}
			// Free-standing boxes the write created go beside their entries, which now sit where the layout put them.
			TMap<UEdGraphNode*, TArray<UEdGraphNode*>> FreeBoxesByEntry;
			for (const TPair<UEdGraphNode*, UEdGraphNode*>& Free : FreeBoxes)
			{
				FreeBoxesByEntry.FindOrAdd(Free.Value).Add(Free.Key);
			}
			for (const TPair<UEdGraphNode*, TArray<UEdGraphNode*>>& Pair : FreeBoxesByEntry)
			{
				if (!PlaceFreeCommentBoxes(Ops, Pair.Value[0]->GetGraph(), *Pair.Key, Pair.Value))
				{
					OutError = FGraphDslError::Make(ErrorCodes::CommentBoxFailed, EGraphDslErrorKind::ApplyFailed, FString::Printf(
						TEXT("no room for a free-standing comment box under entry \"%s\": every slot beside it overlaps another box,")
						TEXT(" encloses a node or sits nearer to another entry; move the entries apart and write again"),
						*Ops.GetNodeInfo(Pair.Key).Title));
					return false;
				}
			}
			return true;
		}

		// Writes update named entries without deleting omitted entries.
		TArray<FString> UpsertWarnings(FBlueprintDslOps& Ops, const TArray<FBlueprintDslGraphInfo>& Infos,
			const TArray<UEdGraph*>& GraphsWritten, const TArray<Forms::FDslDocument>& Entries)
		{
			TMap<FString, int32> Named; // How many forms name each lowercase label.
			for (const Forms::FDslDocument& Entry : Entries)
			{
				++Named.FindOrAdd(Entry.Name.ToLower());
			}
			auto IsFunctionGraph = [&Infos](UEdGraph* Graph)
			{
				for (const FBlueprintDslGraphInfo& Info : Infos)
				{
					if (Info.Graph == Graph)
					{
						return Info.bFunctionGraph;
					}
				}
				return false;
			};
			TArray<FString> Warnings;
			for (UEdGraph* Graph : GraphsWritten)
			{
				const TCHAR* Head = IsFunctionGraph(Graph) ? TEXT("fn") : TEXT("event");
				for (const FString& Label : EntryLabelsIn(Ops, Graph))
				{
					// Each form of a repeatable label names one of its nodes, so nodes past that count were left out too.
					int32* Remaining = Named.Find(Label.ToLower());
					if (Remaining && *Remaining > 0)
					{
						*Remaining -= IsRepeatableEntryLabel(Label) ? 1 : 0;
					}
					else
					{
						// A macro's or collapsed graph's own entry is named by its graph, which may also hold events.
						UEdGraphNode* EntryNode = EntryNodeByLabel(Ops, Graph, Label);
						const bool bTunnelEntry = EntryNode && IsTunnelEntryInfo(Ops.GetNodeInfo(EntryNode));
						Warnings.Add(UpsertKeptWarning(
							FString::Printf(TEXT("entry \"%s\" in graph \"%s\""), *Label, *Graph->GetName()),
							bTunnelEntry ? TunnelEntryHead(*Graph) : Head, Label));
					}
				}
			}
			return Warnings;
		}
	}

	bool LowerBlueprintForms(UObject* Asset, const FString& Scope, const TArray<FDslForm>& Forms,
		TArray<FString>& OutWarnings, FGraphDslError& OutError)
	{
		check(IsInGameThread());

		FBlueprintDslOps* Ops = &NativeOps();
		if (!RequireBlueprint(Asset, OutError))
		{
			return false;
		}
		TArray<Forms::FDslDocument> Entries;
		if (!EntryFormsOf(Forms, Entries, OutError))
		{
			return false;
		}
		const TArray<FBlueprintDslGraphInfo> Infos = Ops->GetGraphInfos(Asset);

		TArray<FLowerJob> Plan;
		TArray<UEdGraph*> WarnGraphs;
		if (Scope.IsEmpty())
		{
			/** Functions, macros and collapsed graphs target their graph; events stay on their page, which can
			 *  be a collapsed graph, or use the first page. */
			TArray<const FBlueprintDslGraphInfo*> Pages;
			TArray<const FBlueprintDslGraphInfo*> EventHolders;
			for (const FBlueprintDslGraphInfo& Info : Infos)
			{
				if (!Info.bFunctionGraph && !Info.bMacroGraph && !Info.bCollapsedGraph)
				{
					Pages.Add(&Info);
				}
				if (!Info.bFunctionGraph && !Info.bMacroGraph)
				{
					EventHolders.Add(&Info);
				}
			}
			TMap<FString, int32> JobIndexByPath;
			// How many earlier forms named each repeatable label (lowercase).
			TMap<FString, int32> RepeatedLabelCounts;
			auto AddToPlan = [&Plan, &JobIndexByPath](UEdGraph* Graph, const FDslForm& Form)
			{
				const FString Key = Graph->GetPathName();
				int32* Index = JobIndexByPath.Find(Key);
				if (!Index)
				{
					FLowerJob Job;
					Job.Graph = Graph;
					Index = &JobIndexByPath.Add(Key, Plan.Add(MoveTemp(Job)));
				}
				Plan[*Index].Forms.Add(Form);
			};
			for (const Forms::FDslDocument& Entry : Entries)
			{
				if (Entry.Head.Equals(TEXT("fn"), ESearchCase::CaseSensitive))
				{
					UEdGraph* Graph = FindFunctionGraphIn(*Ops, Infos, Entry.Name);
					if (!Graph)
					{
						FString UnsupportedMessage;
						if (FindFnOnTunnelGraphMessage(Infos, /*ScopeGraph*/ nullptr, Entry.Name, UnsupportedMessage)
							|| FindUnsupportedGraphMessage(*CastChecked<UBlueprint>(Asset), Infos, Entry.Name, UnsupportedMessage))
						{
							OutError = FGraphDslError::Make(ErrorCodes::UnsupportedGraph, EGraphDslErrorKind::ApplyFailed,
								FString::Printf(TEXT("(fn %s ...): %s"), *Entry.Name, *UnsupportedMessage), Entry.Name, Entry.Form->Line);
							return false;
						}
						// The syntax is valid, but the target graph must already exist.
						OutError = FGraphDslError::Make(ErrorCodes::FnGraphMissing, EGraphDslErrorKind::ApplyFailed, FString::Printf(
							TEXT("(fn %s ...): no function graph named \"%s\" exists in this Blueprint. Create the function first. Graphs: %s"),
							*Entry.Name, *Entry.Name, *TargetGraphNamesRepr(Infos)), Entry.Name, Entry.Form->Line);
						return false;
					}
					AddToPlan(Graph, *Entry.Form);
				}
				else if (IsTunnelEntryHead(Entry.Head))
				{
					UEdGraph* Graph = FindTunnelGraphIn(Infos, Entry, OutError);
					if (!Graph)
					{
						return false;
					}
					AddToPlan(Graph, *Entry.Form);
				}
				else
				{
					if (Pages.IsEmpty())
					{
						OutError = FGraphDslError::Make(ErrorCodes::NoEventGraph, EGraphDslErrorKind::ApplyFailed,
							FString::Printf(TEXT("(event %s ...): this Blueprint has no event graph."), *Entry.Name),
							Entry.Name, Entry.Form->Line);
						return false;
					}
					// The page of each node the label names, in read order; the k-th occurrence of a repeatable label goes to the k-th.
					TArray<UEdGraph*> Owners;
					for (const FBlueprintDslGraphInfo* Page : EventHolders)
					{
						for (const FString& Label : EventLabelsIn(*Ops, Page->Graph))
						{
							if (Names::EqualsNoCase(Label, Entry.Name))
							{
								Owners.Add(Page->Graph);
							}
						}
					}
					const int32 Occurrence = IsRepeatableEntryLabel(Entry.Name) ? RepeatedLabelCounts.FindOrAdd(Entry.Name.ToLower())++ : 0;
					AddToPlan(Owners.IsValidIndex(Occurrence) ? Owners[Occurrence] : ToRawPtr(Pages[0]->Graph), *Entry.Form);
				}
			}
			// Omitted-entry warnings cover the whole asset.
			for (const FBlueprintDslGraphInfo& Info : Infos)
			{
				WarnGraphs.Add(Info.Graph);
			}
		}
		else
		{
			TArray<TPair<UEdGraph*, FString>> Targets;
			if (!ResolveScope(*Ops, Asset, Scope, Targets, OutError))
			{
				return false;
			}
			UEdGraph* Graph = Targets[0].Key;
			const FString Entry = Targets[0].Value;
			if (!Entry.IsEmpty())
			{
				if (!Forms::MatchScopedDocument(Entries, Scope, Entry, FString(), OutError))
				{
					return false;
				}
			}
			FLowerJob Job;
			Job.Graph = Graph;
			for (const Forms::FDslDocument& EntryRef : Entries)
			{
				FString TunnelMessage;
				if (EntryRef.Head.Equals(TEXT("fn"), ESearchCase::CaseSensitive) && FindFnOnTunnelGraphMessage(Infos, Graph, EntryRef.Name, TunnelMessage))
				{
					OutError = FGraphDslError::Make(ErrorCodes::UnsupportedGraph, EGraphDslErrorKind::ApplyFailed,
						FString::Printf(TEXT("(fn %s ...): %s"), *EntryRef.Name, *TunnelMessage), EntryRef.Name, EntryRef.Form->Line);
					return false;
				}
				Job.Forms.Add(*EntryRef.Form);
			}
			Job.EntryName = Entry;
			Plan.Add(MoveTemp(Job));
			if (Entry.IsEmpty())
			{
				WarnGraphs.Add(Graph);
			}
		}

		TArray<FString> RunWarnings;
		if (!RunLower(*Ops, Asset, Infos, Plan, RunWarnings, OutError))
		{
			return false;
		}
		OutWarnings.Append(UpsertWarnings(*Ops, Infos, WarnGraphs, Entries));
		OutWarnings.Append(RunWarnings);
		return true;
	}

	EBpLowerEntryStatus LowerEntryBlueprintForms(UObject* Asset, const FString& Scope, const FString& Entry,
		const FDslForm& EntryForm, TArray<FString>& OutWarnings, FGraphDslError& OutError,
		const FBpStatementClaims* Claims, TArray<UEdGraphNode*>* OutCreated)
	{
		check(IsInGameThread());

		FBlueprintDslOps* Ops = &NativeOps();
		if (!RequireBlueprint(Asset, OutError))
		{
			return EBpLowerEntryStatus::Failed;
		}
		TArray<FDslForm> Forms;
		Forms.Add(EntryForm);
		TArray<Forms::FDslDocument> Entries;
		if (!EntryFormsOf(Forms, Entries, OutError))
		{
			return EBpLowerEntryStatus::Failed;
		}
		if (Entries.Num() != 1)
		{
			// A full rebuild handles shapes other than one entry.
			return EBpLowerEntryStatus::NotImplemented;
		}
		const Forms::FDslDocument& EntryRef = Entries[0];
		if (!Names::EqualsNoCase(EntryRef.Name, Entry))
		{
			return EBpLowerEntryStatus::NotImplemented;
		}

		const TArray<FBlueprintDslGraphInfo> Infos = Ops->GetGraphInfos(Asset);
		UEdGraph* Graph = nullptr;
		if (!Scope.IsEmpty())
		{
			// The first scope segment selects the graph; re-encode it for the nested resolve.
			const TArray<FString> Segments = Names::SplitScopeSegments(Scope);
			TArray<TPair<UEdGraph*, FString>> Targets;
			if (!ResolveScope(*Ops, Asset, Names::EncodeScopeSegment(Segments[0]), Targets, OutError))
			{
				return EBpLowerEntryStatus::Failed;
			}
			Graph = Targets[0].Key;
			FString TunnelMessage;
			if (EntryRef.Head.Equals(TEXT("fn"), ESearchCase::CaseSensitive) && FindFnOnTunnelGraphMessage(Infos, Graph, EntryRef.Name, TunnelMessage))
			{
				OutError = FGraphDslError::Make(ErrorCodes::UnsupportedGraph, EGraphDslErrorKind::ApplyFailed,
					FString::Printf(TEXT("(fn %s ...): %s"), *EntryRef.Name, *TunnelMessage), EntryRef.Name, EntryRef.Form->Line);
				return EBpLowerEntryStatus::Failed;
			}
			/** An entry scope admits only its own entry. Any other entry goes to the whole-document lower,
			 *  which refuses it as it would without this per-entry rewrite. */
			FGraphDslError DiscardedError;
			if (Segments.Num() > 1 && Forms::MatchScopedDocument(Entries, Scope, Segments[1], FString(), DiscardedError) == nullptr)
			{
				return EBpLowerEntryStatus::NotImplemented;
			}
		}
		else if (IsTunnelEntryHead(EntryRef.Head))
		{
			Graph = FindTunnelGraphIn(Infos, EntryRef, OutError);
			if (!Graph)
			{
				return EBpLowerEntryStatus::Failed;
			}
		}
		else if (EntryRef.Head.Equals(TEXT("fn"), ESearchCase::CaseSensitive))
		{
			// Do not confuse a function with a same-named custom event.
			Graph = FindFunctionGraphIn(*Ops, Infos, EntryRef.Name);
			if (!Graph)
			{
				FString UnsupportedMessage;
				if (FindFnOnTunnelGraphMessage(Infos, /*ScopeGraph*/ nullptr, EntryRef.Name, UnsupportedMessage)
					|| FindUnsupportedGraphMessage(*CastChecked<UBlueprint>(Asset), Infos, EntryRef.Name, UnsupportedMessage))
				{
					OutError = FGraphDslError::Make(ErrorCodes::UnsupportedGraph, EGraphDslErrorKind::ApplyFailed,
						FString::Printf(TEXT("(fn %s ...): %s"), *EntryRef.Name, *UnsupportedMessage), EntryRef.Name, EntryRef.Form->Line);
					return EBpLowerEntryStatus::Failed;
				}
				OutError = FGraphDslError::Make(ErrorCodes::FnGraphMissing, EGraphDslErrorKind::ApplyFailed, FString::Printf(
					TEXT("(fn %s ...): no function graph named \"%s\" exists in this Blueprint. Create the function first. Graphs: %s"),
					*EntryRef.Name, *EntryRef.Name, *TargetGraphNamesRepr(Infos)), EntryRef.Name, EntryRef.Form->Line);
				return EBpLowerEntryStatus::Failed;
			}
		}
		else
		{
			Graph = FindEntryGraphIn(*Ops, Infos, EntryRef.Name);
			if (!Graph)
			{
				const FBlueprintDslGraphInfo* FirstPage = nullptr;
				for (const FBlueprintDslGraphInfo& Info : Infos)
				{
					if (!Info.bFunctionGraph && !Info.bMacroGraph && !Info.bCollapsedGraph)
					{
						FirstPage = &Info;
						break;
					}
				}
				if (!FirstPage)
				{
					OutError = FGraphDslError::Make(ErrorCodes::NoEventGraph, EGraphDslErrorKind::ApplyFailed,
						FString::Printf(TEXT("(event %s ...): this Blueprint has no event graph."), *EntryRef.Name),
						EntryRef.Name, EntryRef.Form->Line);
					return EBpLowerEntryStatus::Failed;
				}
				Graph = FirstPage->Graph;
			}
		}

		FLowerJob Job;
		Job.Graph = Graph;
		Job.Forms.Add(*EntryRef.Form);
		Job.EntryName = EntryRef.Name;
		Job.Claims = Claims;
		TArray<FLowerJob> Plan;
		Plan.Add(MoveTemp(Job));
		TArray<FString> RunWarnings;
		bool bScopedEntryOverlap = false;
		if (!RunLower(*Ops, Asset, Infos, Plan, RunWarnings, OutError, &bScopedEntryOverlap, OutCreated))
		{
			// Shared entry graphs require whole-document lowering.
			if (bScopedEntryOverlap)
			{
				return EBpLowerEntryStatus::NotImplemented;
			}
			return EBpLowerEntryStatus::Failed;
		}
		OutWarnings.Append(RunWarnings);
		return EBpLowerEntryStatus::Succeeded;
	}

	EGraphDslDeleteEntry FBlueprintDslDomain::DeleteEntry(UObject* Asset, const FString& Scope, const FString& Head, const FString& Name, FGraphDslError& OutError)
	{
		if (!RequireBlueprint(Asset, OutError))
		{
			return EGraphDslDeleteEntry::Failed;
		}
		if (const FGraphDslError* Refusal = FindMutationRefusal(Asset))
		{
			OutError = *Refusal;
			return EGraphDslDeleteEntry::Failed;
		}
		FBlueprintDslOps* Ops = &NativeOps();
		const TArray<FBlueprintDslGraphInfo> Infos = Ops->GetGraphInfos(Asset);

		if (IsTunnelEntryHead(Head))
		{
			OutError = FGraphDslError::Make(ErrorCodes::EntryDeleteUnsupported, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(%s %s :!delete): macros and collapsed graphs are removed in the Blueprint editor; to empty one, write its entry with no statements."),
				*Head, *Name));
			return EGraphDslDeleteEntry::Failed;
		}

		// Deleting a function removes its graph; scope does not affect function routing.
		if (Head.Equals(TEXT("fn"), ESearchCase::CaseSensitive))
		{
			UEdGraph* Graph = FindFunctionGraphIn(*Ops, Infos, Name);
			if (!Graph)
			{
				return EGraphDslDeleteEntry::NotFound;
			}
			// The mutation preflight covered only the scoped graphs, and this graph can be outside them.
			if (Asset->IsA<ULevelScriptBlueprint>())
			{
				const UEdGraph* const Graphs[] = { Graph };
				if (!CheckNoLevelActorReferences(Graphs, /*ScopeNodes*/ nullptr, OutError))
				{
					return EGraphDslDeleteEntry::Failed;
				}
			}
			// An animation node can bind a property to a function of an Animation Blueprint, and the compile check that follows a write
			// reports a binding that no longer resolves as a warning, so the write would succeed and leave the binding broken.
			if (Asset->IsA<UAnimBlueprint>())
			{
				OutError = FGraphDslError::Make(ErrorCodes::GraphDeleteFailed, EGraphDslErrorKind::ApplyFailed, FString::Printf(
					TEXT("(fn %s :!delete): an animation node can bind a property to a function of an Animation Blueprint, so delete it in the editor."), *Name));
				return EGraphDslDeleteEntry::Failed;
			}
			// The designer calls a bound function by its graph, so deleting it would leave the binding dangling.
			const TArray<FString> Bindings = UE::BlueprintDsl::GetDesignerBindingsOf(*CastChecked<UBlueprint>(Asset), *Graph);
			if (!Bindings.IsEmpty())
			{
				OutError = FGraphDslError::Make(ErrorCodes::BoundFunctionDelete, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(fn %s :!delete): the Designer binds %s to this function, and deleting it would break the binding. Unbind %s in the Designer first."),
					*Name, *FString::Join(Bindings, TEXT(", ")), *FString::Join(Bindings, TEXT(", "))));
				return EGraphDslDeleteEntry::Failed;
			}
			const FBlueprintDslOpResult Result = Ops->DeleteGraph(Graph);
			if (!Result.bSuccess)
			{
				OutError = FGraphDslError::Make(ErrorCodes::GraphDeleteFailed, EGraphDslErrorKind::ApplyFailed, FString::Printf(
					TEXT("(fn %s :!delete): %s"), *Name, *Result.Error));
				return EGraphDslDeleteEntry::Failed;
			}
			return EGraphDslDeleteEntry::Deleted;
		}

		// A scope selects the event page; otherwise search all event pages.
		UEdGraph* Graph = nullptr;
		UEdGraphNode* Entry = nullptr;
		if (!Scope.IsEmpty())
		{
			TArray<TPair<UEdGraph*, FString>> Targets;
			if (!ResolveScope(*Ops, Asset, Scope, Targets, OutError))
			{
				return EGraphDslDeleteEntry::Failed;
			}
			if (Targets.Num() != 1)
			{
				OutError = FGraphDslError::Make(ErrorCodes::EventDeleteNeedsScope, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(event %s :!delete) needs a single-graph scope or a whole-asset write."), *Name));
				return EGraphDslDeleteEntry::Failed;
			}
			Graph = Targets[0].Key;
		}
		// A repeatable label can name several entries, and a delete would have to guess which.
		TArray<UEdGraph*> SearchGraphs;
		if (Graph)
		{
			SearchGraphs.Add(Graph);
		}
		else
		{
			for (const FBlueprintDslGraphInfo& GraphInfo : Infos)
			{
				if (!GraphInfo.bFunctionGraph)
				{
					SearchGraphs.Add(GraphInfo.Graph);
				}
			}
		}
		int32 Named = 0;
		for (UEdGraph* SearchGraph : SearchGraphs)
		{
			const TArray<UEdGraphNode*> Matches = EntryNodesByLabel(*Ops, SearchGraph, Name);
			Named += Matches.Num();
			if (!Entry && !Matches.IsEmpty())
			{
				Entry = Matches[0];
				Graph = SearchGraph;
			}
		}
		if (Named > 1)
		{
			OutError = FGraphDslError::Make(ErrorCodes::DuplicateEntryLabel, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(event %s :!delete): %d entries share this label, so a delete cannot pick one. Remove the one you no longer want in the editor."),
				*Name, Named));
			return EGraphDslDeleteEntry::Failed;
		}
		if (!Entry || !Graph)
		{
			return EGraphDslDeleteEntry::NotFound;
		}

		// Delete the full connected subgraph unless it reaches another entry.
		auto InfoFor = [Ops](const UEdGraphNode* Node)
		{
			return Ops->GetNodeInfo(const_cast<UEdGraphNode*>(Node));
		};
		const TSet<const UEdGraphNode*> Doomed = UndirectedReachableNodes(Entry, InfoFor);
		for (const UEdGraphNode* Node : Doomed)
		{
			if (Node == Entry)
			{
				continue;
			}
			const FBlueprintDslNodeInfo NodeInfo = InfoFor(Node);
			if (IsEntryNode(NodeInfo))
			{
				OutError = FGraphDslError::Make(ErrorCodes::EntrySharesNodes, EGraphDslErrorKind::ApplyFailed, FString::Printf(
					TEXT("(event %s :!delete): the entry shares nodes with entry \"%s\"; rewrite the graph with a whole write instead of deleting."),
					*Name, *EntryLabelFor(NodeInfo)));
				return EGraphDslDeleteEntry::Failed;
			}
		}

		// The entry's free-standing boxes print in its body, so they go with it.
		{
			const TArray<UEdGraphNode*> GraphNodes = Ops->GetNodes(Graph);
			const TArray<UEdGraphNode*> BodyEntries = FreeCommentBoxEntries(*Ops, Graph);
			for (UEdGraphNode* Box : Ops->ListCommentBoxes(Graph))
			{
				if (IsFreeCommentBox(Box, GraphNodes) && FreeCommentBoxEntry(Box, BodyEntries) == Entry)
				{
					Ops->RemoveCommentBox(Box);
				}
			}
		}

		// Delete boxes only when every registered member is deleted.
		for (UEdGraphNode* Box : Ops->ListCommentBoxes(Graph))
		{
			const TArray<UEdGraphNode*> Members = Ops->GetCommentInfo(Box).RegisteredMembers;
			bool bAllDoomed = Members.Num() > 0;
			for (UEdGraphNode* Member : Members)
			{
				bAllDoomed &= Doomed.Contains(Member);
			}
			if (bAllDoomed)
			{
				Ops->RemoveCommentBox(Box);
			}
		}
		for (const UEdGraphNode* Node : Doomed)
		{
			// A collapsed node's graph reads as an entry of its own, so deleting another entry keeps it, as a write that omits it does.
			if (IsCollapsedAnchor(Node))
			{
				continue;
			}
			const FBlueprintDslOpResult Result = Ops->DeleteNode(const_cast<UEdGraphNode*>(Node));
			if (!Result.bSuccess)
			{
				OutError = FGraphDslError::Make(ErrorCodes::NodeDeleteFailed, EGraphDslErrorKind::ApplyFailed, FString::Printf(
					TEXT("(event %s :!delete): %s"), *Name, *Result.Error));
				return EGraphDslDeleteEntry::Failed;
			}
		}
		return EGraphDslDeleteEntry::Deleted;
	}

	// Mutation lifecycle

	const FGraphDslError* FBlueprintDslDomain::FindMutationRefusal(const UObject* Asset)
	{
		const FBpMutationScratch* Scratch = FindScratch(Asset);
		return Scratch && Scratch->LevelActorRefusal.IsSet() ? &Scratch->LevelActorRefusal.GetValue() : nullptr;
	}

	TSet<FString>* FBlueprintDslDomain::FindWrittenGraphPaths(const UObject* Asset)
	{
		FBpMutationScratch* Scratch = FindScratch(Asset);
		return Scratch ? &Scratch->WrittenGraphPaths : nullptr;
	}

	void FBlueprintDslDomain::OnBeginMutation(UBlueprint* Blueprint, const FString& Scope)
	{
		FBlueprintDslOps* Ops = GranularOps(Blueprint);
		if (!Ops)
		{
			return;
		}
		// A designer binding checks its function only when the widget compiles, so the verify step compares signatures itself.
		ScratchFor(Blueprint).BoundSignatures = CaptureBoundSignatures(*Ops, *Blueprint);
		// Lowering deletes stale nodes, so a level actor reference must be refused before it can be dropped unseen.
		if (Blueprint->IsA<ULevelScriptBlueprint>())
		{
			TArray<const UEdGraph*> Graphs;
			// An entry scope writes only what its entry reaches, so only that can drop a reference.
			TSet<const UEdGraphNode*> EntryScopeNodes;
			bool bEntryScoped = false;
			if (Scope.IsEmpty())
			{
				for (const FBlueprintDslGraphInfo& GraphInfo : Ops->GetGraphInfos(Blueprint))
				{
					Graphs.Add(GraphInfo.Graph);
				}
			}
			else
			{
				TArray<TPair<UEdGraph*, FString>> Targets;
				FGraphDslError ScopeError;
				if (ResolveScope(*Ops, Blueprint, Scope, Targets, ScopeError))
				{
					for (const TPair<UEdGraph*, FString>& Target : Targets)
					{
						Graphs.Add(Target.Key);
						if (!Target.Value.IsEmpty())
						{
							bEntryScoped = true;
							auto InfoFor = [Ops](const UEdGraphNode* Node)
							{
								return Ops->GetNodeInfo(const_cast<UEdGraphNode*>(Node));
							};
							for (const UEdGraphNode* Entry : EntryNodesByLabel(*Ops, Target.Key, Target.Value))
							{
								EntryScopeNodes.Append(UndirectedReachableNodes(Entry, InfoFor));
							}
						}
					}
				}
			}
			FGraphDslError Refusal;
			if (!CheckNoLevelActorReferences(Graphs, bEntryScoped ? &EntryScopeNodes : nullptr, Refusal))
			{
				ScratchFor(Blueprint).LevelActorRefusal = MoveTemp(Refusal);
				return;
			}
		}
		// Capture existing compile errors without disturbing entry order.
		const FBlueprintDslCompileResult Result = CompileKeepingEntryPositions(*Ops, Blueprint);
		if (Result.bSuccess)
		{
			ScratchFor(Blueprint).BeforeCompileErrors = Result.NodeErrors;
		}
		// Without a successful baseline compile, later errors cannot be attributed to the write.
	}

	void FBlueprintDslDomain::OnEndMutation(UBlueprint* Blueprint, const FString& /*Scope*/, bool bSuccess, FBpMutationScratch* Scratch)
	{
		// Place new nodes after connections reveal their upstream anchors.
		if (!bSuccess || !Scratch || (Scratch->PendingPlacements.IsEmpty() && Scratch->PendingBoxFits.IsEmpty()))
		{
			return;
		}
		FBlueprintDslOps* Ops = GranularOps(Blueprint);
		if (!Ops)
		{
			return;
		}
		TSet<const UEdGraphNode*> Unplaced;
		TSet<const UEdGraphNode*> Placed;
		for (const TWeakObjectPtr<UEdGraphNode>& Weak : Scratch->PendingPlacements)
		{
			if (const UEdGraphNode* Node = Weak.Get())
			{
				Unplaced.Add(Node);
			}
		}
		// Account for the upstream node's estimated width.
		auto EstimatedWidthOf = [&Ops](const FBlueprintDslNodeInfo& Info) -> int32
		{
			int32 MaxIn = 0;
			for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
			{
				MaxIn = FMath::Max(MaxIn, Pin.Name.Len());
			}
			int32 MaxOut = 0;
			for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
			{
				MaxOut = FMath::Max(MaxOut, Pin.Name.Len());
			}
			return LayeredLayout::EstimateNodeSize(
				Info.Title, Info.InputPins.Num(), Info.OutputPins.Num(), MaxIn, MaxOut).X;
		};

		auto Place = [&Ops, &Placed](UEdGraphNode* Node, const TOptional<FIntPoint>& Anchor, int32 AnchorWidth)
		{
			Placed.Add(Node);
			TArray<FIntPoint> Occupied;
			for (UEdGraphNode* Other : Ops->GetNodes(Node->GetGraph()))
			{
				if (Other && Other != Node)
				{
					Occupied.Add(Ops->GetNodeInfo(Other).Position);
				}
			}
			const FIntPoint Pos = LayeredLayout::PlaceCreatedNode(Anchor, AnchorWidth, Occupied);
			Node->Modify();
			Node->NodePosX = Pos.X;
			Node->NodePosY = Pos.Y;
		};

		// A node no placed node feeds, such as a value with only literal inputs, waits to go beside the node it feeds.
		TArray<UEdGraphNode*> ByConsumer;
		for (const TWeakObjectPtr<UEdGraphNode>& Weak : Scratch->PendingPlacements)
		{
			UEdGraphNode* Node = Weak.Get();
			if (!Node || !Node->GetGraph())
			{
				continue;
			}
			// Detached nodes can remain weak-pointer-valid.
			TArray<UEdGraphNode*> GraphNodes = Ops->GetNodes(Node->GetGraph());
			if (!GraphNodes.Contains(Node))
			{
				continue;
			}

			// Anchor to the rightmost already placed input source.
			const FBlueprintDslNodeInfo NodeInfo = Ops->GetNodeInfo(Node);
			TOptional<FIntPoint> Deepest;
			int32 DeepestWidth = LayeredLayout::NodeWidth;
			for (const FBlueprintDslPinInfo& Pin : NodeInfo.InputPins)
			{
				for (const FBlueprintDslPinRef& Source : Pin.ConnectedPins)
				{
					if (!Source.Node || Source.Node == Node || Unplaced.Contains(Source.Node))
					{
						continue;
					}
					const FBlueprintDslNodeInfo SourceInfo = Ops->GetNodeInfo(Source.Node);
					if (!Deepest.IsSet() || SourceInfo.Position.X > Deepest->X)
					{
						Deepest = SourceInfo.Position;
						DeepestWidth = EstimatedWidthOf(SourceInfo);
					}
				}
			}
			if (!Deepest.IsSet() && NodeInfo.OutputPins.ContainsByPredicate([](const FBlueprintDslPinInfo& Pin) { return !Pin.ConnectedPins.IsEmpty(); }))
			{
				ByConsumer.Add(Node);
				continue;
			}
			Unplaced.Remove(Node);
			Place(Node, Deepest, DeepestWidth);
		}

		// Each waiting node goes below and left of a placed node it feeds; a chain of them places from its consumer back.
		for (bool bPlacedAny = true; bPlacedAny && !ByConsumer.IsEmpty();)
		{
			bPlacedAny = false;
			for (int32 Index = 0; Index < ByConsumer.Num(); ++Index)
			{
				UEdGraphNode* Node = ByConsumer[Index];
				TOptional<FIntPoint> Consumer;
				for (const FBlueprintDslPinInfo& Pin : Ops->GetNodeInfo(Node).OutputPins)
				{
					for (const FBlueprintDslPinRef& Target : Pin.ConnectedPins)
					{
						if (!Consumer.IsSet() && Target.Node && Target.Node != Node && !Unplaced.Contains(Target.Node))
						{
							Consumer = Ops->GetNodeInfo(Target.Node).Position;
						}
					}
				}
				if (Consumer.IsSet())
				{
					// PlaceCreatedNode puts a node one column right of its anchor, so anchoring two columns left lands one left.
					Unplaced.Remove(Node);
					Place(Node, FIntPoint(Consumer->X - 2 * LayeredLayout::ColumnStride, Consumer->Y + LayeredLayout::RowStride), LayeredLayout::NodeWidth);
					ByConsumer.RemoveAt(Index--);
					bPlacedAny = true;
				}
			}
		}
		for (UEdGraphNode* Node : ByConsumer)
		{
			Unplaced.Remove(Node);
			Place(Node, TOptional<FIntPoint>(), LayeredLayout::NodeWidth);
		}

		// Boxes were sized around their members before placement moved them, so they enclose them where placement left them.
		TSet<UEdGraph*> Graphs;
		TSet<const UEdGraphNode*> BoxesToFit;
		for (const TWeakObjectPtr<UEdGraphNode>& Weak : Scratch->PendingBoxFits)
		{
			if (UEdGraphNode* Box = Weak.Get(); Box && Box->GetGraph())
			{
				Graphs.Add(Box->GetGraph());
				BoxesToFit.Add(Box);
			}
		}
		for (const UEdGraphNode* Node : Placed)
		{
			Graphs.Add(Node->GetGraph());
		}
		for (UEdGraph* Graph : Graphs)
		{
			for (UEdGraphNode* Box : Ops->ListCommentBoxes(Graph))
			{
				const UEdGraphNode_Comment* Comment = Cast<UEdGraphNode_Comment>(Box);
				const bool bHoldsPlaced = Comment && Comment->GetNodesUnderComment().ContainsByPredicate(
					[&Placed](const UObject* Member) { return Placed.Contains(Cast<UEdGraphNode>(Member)); });
				if (BoxesToFit.Contains(Box) || bHoldsPlaced)
				{
					Ops->FitCommentBox(Box);
				}
			}
		}
	}

	bool FBlueprintDslDomain::VerifyAfterMutation(UObject* Asset, const FString& /*Scope*/, FGraphDslError& OutError)
	{
		// Compile once after either mutation path.
		FBlueprintDslOps* Ops = GranularOps(Asset);
		if (!Ops)
		{
			return true;
		}
		// A changed bound signature compiles cleanly as K2 and breaks the binding silently, so it is refused first.
		if (const FBpMutationScratch* BindingScratch = FindScratch(Asset))
		{
			const UBlueprint* Blueprint = CastChecked<UBlueprint>(Asset);
			for (const FBpMutationScratch::FBoundSignature& Bound : BindingScratch->BoundSignatures)
			{
				const UEdGraph* Graph = Bound.Graph.Get();
				if (!Graph || !Blueprint->FunctionGraphs.Contains(Graph))
				{
					OutError = FGraphDslError::Make(ErrorCodes::BoundFunctionDelete, EGraphDslErrorKind::ApplyFailed, FString::Printf(
						TEXT("(fn %s ...): the write removed this function, which the Designer binds %s to. Unbind %s in the Designer first."),
						*Bound.FunctionName, *Bound.Bindings, *Bound.Bindings), Bound.FunctionName);
					return false;
				}
				const FString Signature = FunctionGraphSignature(*Graph);
				if (!Signature.Equals(Bound.Signature, ESearchCase::CaseSensitive))
				{
					OutError = FGraphDslError::Make(ErrorCodes::BoundFunctionSignature, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("(fn %s ...): the Designer binds %s to this function, which calls it with the signature %s; the write would change it to %s. Keep the signature, or unbind %s in the Designer first."),
						*Bound.FunctionName, *Bound.Bindings, *Bound.Signature, *Signature, *Bound.Bindings), Bound.FunctionName);
					return false;
				}
			}
		}
		const FBlueprintDslCompileResult Result = CompileKeepingEntryPositions(*Ops, Asset);
		if (!Result.bSuccess)
		{
			OutError = FGraphDslError::Make(ErrorCodes::CompileErrors, EGraphDslErrorKind::ApplyFailed, Result.Error);
			return false;
		}
		const FBpMutationScratch* Scratch = FindScratch(Asset);
		if (!Scratch || !Scratch->BeforeCompileErrors.IsSet())
		{
			// Without a baseline, compilation still runs but new errors cannot be isolated.
			return true;
		}
		/** An error line is '[Graph] "Title": message' (CompileBlueprint). Diff on the message
		 * alone: a write may legitimately retitle the graph or node a PRE-EXISTING error sits
		 * on, and that must not read as a new error. An error moving between same-message
		 * nodes therefore also reads as pre-existing - the safe direction. */
		auto ErrorKey = [](const FString& Line) -> FString
		{
			const int32 TitleStart = Line.Find(TEXT("] \""), ESearchCase::CaseSensitive);
			if (TitleStart == INDEX_NONE)
			{
				return Line;
			}
			const int32 Split = Line.Find(TEXT("\": "), ESearchCase::CaseSensitive, ESearchDir::FromStart, TitleStart + 3);
			return Split == INDEX_NONE ? Line : Line.Mid(Split + 3);
		};
		// Count-aware: duplicating an erroring node introduces a real new error instance.
		TMap<FString, int32> BaselineCounts;
		for (const FString& Before : Scratch->BeforeCompileErrors.GetValue())
		{
			++BaselineCounts.FindOrAdd(ErrorKey(Before));
		}
		TArray<FString> NewErrors;
		for (const FString& ErrorLine : Result.NodeErrors)
		{
			int32* Remaining = BaselineCounts.Find(ErrorKey(ErrorLine));
			if (Remaining != nullptr && *Remaining > 0)
			{
				--*Remaining;
			}
			else
			{
				NewErrors.Add(ErrorLine);
			}
		}
		if (!NewErrors.IsEmpty())
		{
			OutError = FGraphDslError::Make(ErrorCodes::CompileErrors, EGraphDslErrorKind::ApplyFailed,
				TEXT("The DSL you wrote introduced compile errors:"));
			for (const FString& ErrorLine : NewErrors)
			{
				OutError.Items.Add(FGraphDslErrorItem{ ErrorCodes::CompileErrors, ErrorLine });
			}
			return false;
		}
		return true;
	}

	bool FBlueprintDslDomain::GetNodeSchema(UObject* Asset, const FString& NodeType, FGraphDslNodeSchema& OutSchema, FGraphDslError& OutError) const
	{
		UBlueprint* Blueprint = RequireBlueprint(Asset, OutError);
		if (!Blueprint)
		{
			return false;
		}
		FBlueprintDslOps& Ops = NativeOps();
		// Any dialect-visible graph resolves the shared palette; the main page leads the list.
		const TArray<FBlueprintDslGraphInfo> Graphs = Ops.GetGraphInfos(Blueprint);
		if (Graphs.IsEmpty() || !Graphs[0].Graph)
		{
			OutError = FGraphDslError::Make(ErrorCodes::SchemaUnsupported, EGraphDslErrorKind::Internal, FString::Printf(
				TEXT("'%s' has no graphs to resolve node types against."), *Blueprint->GetPathName()));
			return false;
		}
		/** The pin probe creates and removes a template node, a net-zero mutation (the op restores
		 * the dirty flag). Its Modify events must not bump the change counter and stale sessions;
		 * everything the tracker sees inside this synchronous call is probe-caused. */
		TGuardValue<bool> SuppressTracking(bSuppressChangeTracking, true);
		const FBlueprintDslNodeInfoResult Result = Ops.GetNodeTypePins(Graphs[0].Graph, NodeType);
		if (!Result.bSuccess)
		{
			OutError = FGraphDslError::Make(ErrorCodes::UnknownNodeType, EGraphDslErrorKind::BadArgs, Result.Error);
			return false;
		}
		// A Blueprint node's schema is its pins; there is no separate property surface.
		OutSchema.SchemaDslText = NodeSchemaText(Result.NodeInfo);
		return true;
	}

	// Change tracking

	uint64 FBlueprintDslDomain::GetChangeCounter(UObject* Asset) const
	{
		UBlueprint* Blueprint = Cast<UBlueprint>(Asset);
		if (!Blueprint || bUnsubscribed)
		{
			return 0;
		}
		// Node edits may call Modify() without broadcasting Blueprint.OnChanged().
		if (!ObjectModifiedHandle.IsValid())
		{
			ObjectModifiedHandle = FCoreUObjectDelegates::OnObjectModified.AddRaw(
				const_cast<FBlueprintDslDomain*>(this), &FBlueprintDslDomain::OnAnyObjectModified);
		}
		return ChangeTracker.CounterFor(Blueprint);
	}

	void FBlueprintDslDomain::OnBlueprintEvent(UBlueprint* Blueprint) const
	{
		if (bSuppressChangeTracking)
		{
			return;
		}
		ChangeTracker.Bump(Blueprint);
	}

	void FBlueprintDslDomain::OnAnyObjectModified(UObject* Object) const
	{
		// Change tracking is game-thread-only; asynchronous loads do not invalidate sessions.
		if (Object == nullptr || !IsInGameThread() || bSuppressChangeTracking || ChangeTracker.IsEmpty())
		{
			return;
		}
		UBlueprint* Blueprint = Cast<UBlueprint>(Object);
		if (Blueprint == nullptr)
		{
			Blueprint = Object->GetTypedOuter<UBlueprint>();
		}
		ChangeTracker.Bump(Blueprint);
	}

	void FBlueprintDslDomain::UnsubscribeAll()
	{
		bUnsubscribed = true;
		ChangeTracker.UnsubscribeAll();
		if (ObjectModifiedHandle.IsValid())
		{
			FCoreUObjectDelegates::OnObjectModified.Remove(ObjectModifiedHandle);
			ObjectModifiedHandle.Reset();
		}
	}
}
