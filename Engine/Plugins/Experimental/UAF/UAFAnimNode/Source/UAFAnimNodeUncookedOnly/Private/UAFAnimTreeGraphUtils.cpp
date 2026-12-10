// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimNode/UAFAnimTreeGraphUtils.h"

#include "AnimNode/UAFAnimTreeEdGraph.h"
#include "AnimNode/UAFAnimTreeEdGraphNode.h"
#include "AnimNode/UAFAnimTreeEdGraphOutputNode.h"
#include "AnimNode/UAFAnimTreeGraphTypes.h"
#include "UAFEdGraphScriptingUtils.h"
#include "AssetRegistry/AssetData.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "CoreGlobals.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "Editor.h"
#include "Editor/AssetReferenceFilter.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Logging/TokenizedMessage.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDesc.h"
#include "UAF/AnimNodeCore/UAFAnimNodeDescEx.h"
#include "UAF/AnimNodeCore/UAFAnimTree.h"
#include "UAF/AnimNodes/IUAFAnimNodeDescValidationSink.h"
#include "UAF/AnimNodes/UAFModifierInputNode.h"
#include "UAF/AnimNodes/UAFModifierTreeNode.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "UAFAnimTreeGraphUtils"

namespace UE::UAF::UncookedOnly::AnimTreeGraph
{
	namespace Private
	{
		/** A child node entry's contents, lifted off a descriptor before the entry is emptied. */
		struct FExtractedChild
		{
			FName EntryName;
			TInstancedStruct<FUAFAnimNodeDesc> Desc;
		};

		static TInstancedStruct<FUAFAnimNodeDesc> MakeDescFromInstancedStruct(const FInstancedStruct& Source)
		{
			TInstancedStruct<FUAFAnimNodeDesc> Result;
			if (Source.IsValid())
			{
				Result.InitializeAsScriptStruct(Source.GetScriptStruct(), Source.GetMemory());
			}

			return Result;
		}

		// Create a Node for an AnimNodeDesc, Create its children and link them
		static UUAFAnimTreeEdGraphNode* CreateNodeFromDesc(UUAFAnimTreeEdGraph& Graph, const TInstancedStruct<FUAFAnimNodeDesc>& InDesc, FGraphBuildResult& OutResult)
		{
			if (!InDesc.IsValid())
			{
				return nullptr;
			}

			TInstancedStruct<FUAFAnimNodeDesc> Authored = InDesc;

			// Lift the children out before the node is created
			TArray<FExtractedChild> ExtractedChildren;
			uint8* AuthoredMemory = Authored.GetMutableMemory();

			for (const FUAFChildNodeEntry& Entry : GetChildNodeEntries(Authored.GetScriptStruct()))
			{
				FExtractedChild& Child = ExtractedChildren.AddDefaulted_GetRef();
				Child.EntryName = Entry.Name;

				if (Entry.Kind == EUAFChildNodeEntryKind::DescEx)
				{
					// Reading the baked node rather than the base and modifiers.
					FUAFAnimNodeDescEx* ChildDescEx = Entry.Property->ContainerPtrToValuePtr<FUAFAnimNodeDescEx>(AuthoredMemory);
					Child.Desc = ChildDescEx->Get();
					*ChildDescEx = FUAFAnimNodeDescEx();
				}
				else
				{
					FInstancedStruct* Nested = Entry.Property->ContainerPtrToValuePtr<FInstancedStruct>(AuthoredMemory);
					Child.Desc = MakeDescFromInstancedStruct(*Nested);
					Nested->Reset();
				}
			}

			FGraphNodeCreator<UUAFAnimTreeEdGraphNode> NodeCreator(Graph);
			UUAFAnimTreeEdGraphNode* Node = NodeCreator.CreateNode(/*bSelectNewNode*/ false);

			// Named as the descriptor says, made unique when the name is taken, such as by the node a paste copied
			const FName RequestedName = Authored.Get().NodeName;
			FString InvalidReason;
			if (!RequestedName.IsNone() && EdGraphScripting::IsValidNodeName(RequestedName.ToString(), InvalidReason))
			{
				Node->Rename(*EdGraphScripting::MakeUniqueNodeName(Graph, RequestedName.ToString()).ToString(), nullptr, REN_DontCreateRedirectors);
			}

			Node->NodeData = MoveTemp(Authored);
			NodeCreator.Finalize();

			OutResult.CreatedNodes.Add(Node);

			for (const FExtractedChild& Child : ExtractedChildren)
			{
				UUAFAnimTreeEdGraphNode* ChildNode = CreateNodeFromDesc(Graph, Child.Desc, OutResult);
				if (ChildNode == nullptr)
				{
					continue;
				}

				if (UEdGraphPin* InputPin = Node->GetInputPin(Child.EntryName))
				{
					InputPin->MakeLinkTo(ChildNode->GetOutputPin());
				}
			}

			return Node;
		}

		/**
		 * Reports a problem to the compile log and leaves a badge on the node responsible.
		 * Messages are written with an @@ where the node's name belongs, which the log turns into a link to it.
		 */
		static void ReportNodeIssue(FCompilerResultsLog& Log, UEdGraphNode* Node, EMessageSeverity::Type Severity, const FString& Message)
		{
			if (Node == nullptr)
			{
				const FString NodelessMessage = Message.Replace(TEXT("@@"), TEXT("This anim tree"));
				if (Severity == EMessageSeverity::Error)
				{
					Log.Error(*NodelessMessage);
				}
				else
				{
					Log.Warning(*NodelessMessage);
				}

				return;
			}

			if (Severity == EMessageSeverity::Error)
			{
				Log.Error(*Message, Node);
			}
			else
			{
				Log.Warning(*Message, Node);
			}

			const FString NodeMessage = Message.Replace(TEXT("@@"), TEXT("This node"));
			if (UUAFAnimTreeEdGraphNode* AnimNode = Cast<UUAFAnimTreeEdGraphNode>(Node))
			{
				AnimNode->AddCompilerMessage(Severity, NodeMessage);
			}
			else
			{
				// The output node is the only other node that gets reported against, and only ever once per compile,
				// so the single message UEdGraphNode carries is enough for it.
				Node->bHasCompilerMessage = true;
				Node->ErrorType = Severity;
				Node->ErrorMsg = NodeMessage;
			}
		}

		/** Routes what a descriptor reports about itself to the compile log and the node's badge. */
		class FNodeValidationSink : public IUAFAnimNodeDescValidationSink
		{
		public:
			FNodeValidationSink(FCompilerResultsLog& InLog, UEdGraphNode* InNode)
				: Log(InLog)
				, Node(InNode)
			{
			}

			virtual void AddError(const FText& Message) override
			{
				ReportNodeIssue(Log, Node, EMessageSeverity::Error, Message.ToString());
			}

			virtual void AddWarning(const FText& Message) override
			{
				ReportNodeIssue(Log, Node, EMessageSeverity::Warning, Message.ToString());
			}

		private:
			FCompilerResultsLog& Log;
			UEdGraphNode* Node = nullptr;
		};

		struct FCompileContext
		{
			/** Null when reading a subtree back rather than compiling: errors are collected and no node is badged. */
			FCompilerResultsLog* Log = nullptr;
			TArray<FString> Errors;

			/**
			 * Whether a FUAFAnimNodeDescEx input gets its baked node, as the runtime needs. Without it the child is only
			 * the input's base, so a read back tree holds each subtree once.
			 */
			bool bBakeDescEx = true;

			TMap<const UUAFAnimTreeEdGraphNode*, TInstancedStruct<FUAFAnimNodeDesc>> Memo;

			/** The nodes currently being resolved, so a cycle is caught rather than recursed into forever. */
			TArray<const UUAFAnimTreeEdGraphNode*> Stack;
		};

		static void ReportNodeIssue(FCompileContext& Context, UEdGraphNode* Node, EMessageSeverity::Type Severity, const FString& Message)
		{
			if (Context.Log != nullptr)
			{
				ReportNodeIssue(*Context.Log, Node, Severity, Message);
			}
			else if (Severity == EMessageSeverity::Error)
			{
				Context.Errors.Add(Message.Replace(TEXT("@@"), Node != nullptr ? *FString::Printf(TEXT("'%s'"), *Node->GetName()) : TEXT("This anim tree")));
			}
		}

		static TInstancedStruct<FUAFAnimNodeDesc> BuildNode(UUAFAnimTreeEdGraphNode& Node, FCompileContext& Context);

		/** Sets the base of a FUAFAnimNodeDescEx and leaves its baked node empty, which building from it fills. */
		static void SetBaseWithoutBaking(FUAFAnimNodeDescEx& DescEx, const TInstancedStruct<FUAFAnimNodeDesc>& Base)
		{
			// The base is private, and every setter bakes
			static const FProperty* BaseProperty = FUAFAnimNodeDescEx::StaticStruct()->FindPropertyByName(TEXT("BaseNode"));
			check(BaseProperty != nullptr);
			*BaseProperty->ContainerPtrToValuePtr<TInstancedStruct<FUAFAnimNodeDesc>>(&DescEx) = Base;
		}

		/** Compiles whatever feeds InputPin, or returns an invalid descriptor if nothing does. */
		static TInstancedStruct<FUAFAnimNodeDesc> BuildFromPin(UEdGraphPin* InputPin, FCompileContext& Context)
		{
			if (InputPin == nullptr || InputPin->LinkedTo.IsEmpty())
			{
				return TInstancedStruct<FUAFAnimNodeDesc>();
			}

			// Input pins hold a single link: the schema replaces rather than adds.
			UEdGraphPin* SourcePin = InputPin->LinkedTo[0];
			UUAFAnimTreeEdGraphNode* SourceNode = SourcePin != nullptr
				? Cast<UUAFAnimTreeEdGraphNode>(SourcePin->GetOwningNodeUnchecked())
				: nullptr;

			if (SourceNode == nullptr)
			{
				ReportNodeIssue(Context, InputPin->GetOwningNodeUnchecked(), EMessageSeverity::Error,
					LOCTEXT("UnsupportedSource", "@@ is fed by something that is not an anim node.").ToString());
				return TInstancedStruct<FUAFAnimNodeDesc>();
			}

			return BuildNode(*SourceNode, Context);
		}

		static TInstancedStruct<FUAFAnimNodeDesc> BuildNode(UUAFAnimTreeEdGraphNode& Node, FCompileContext& Context)
		{
			if (Context.Stack.Contains(&Node))
			{
				ReportNodeIssue(Context, &Node, EMessageSeverity::Error,
					LOCTEXT("CycleFound", "@@ is part of a cycle. Anim trees must be acyclic.").ToString());
				return TInstancedStruct<FUAFAnimNodeDesc>();
			}

			if (const TInstancedStruct<FUAFAnimNodeDesc>* Cached = Context.Memo.Find(&Node))
			{
				return *Cached;
			}

			// The compiled form is a by-value tree with no way to share a subtree. The schema stops this being
			// authored, but a migrated or pasted graph can still contain it.
			const UEdGraphPin* OutputPin = Node.GetOutputPin();
			if (OutputPin != nullptr && OutputPin->LinkedTo.Num() > 1)
			{
				ReportNodeIssue(Context, &Node, EMessageSeverity::Error,
					LOCTEXT("PoseFansOut", "@@ feeds more than one input. Use Cache Pose and Push Cached Pose to reuse a pose.").ToString());
				return TInstancedStruct<FUAFAnimNodeDesc>();
			}

			Context.Stack.Push(&Node);
			TInstancedStruct<FUAFAnimNodeDesc> Result = [&Node, &Context]()
			{
				TArray<UEdGraphPin*> InputPins;
				Node.GetInputPins(InputPins);

				// A disabled node is a straight passthrough to its first child.
				if (!Node.IsNodeEnabled())
				{
					// A read back tree replaces the subtree it came from, so the disabled node and its other inputs would be lost
					if (Context.Log == nullptr)
					{
						ReportNodeIssue(Context, &Node, EMessageSeverity::Error,
							LOCTEXT("DisabledInRead", "@@ is disabled, and a descriptor cannot hold a disabled node.").ToString());
						return TInstancedStruct<FUAFAnimNodeDesc>();
					}


					if (InputPins.IsEmpty())
					{
						ReportNodeIssue(Context, &Node, EMessageSeverity::Warning,
							LOCTEXT("DisabledLeaf", "@@ is disabled and has no input, so this branch produces no pose.").ToString());
						return TInstancedStruct<FUAFAnimNodeDesc>();
					}

					return BuildFromPin(InputPins[0], Context);
				}

				if (!Node.NodeData.IsValid())
				{
					ReportNodeIssue(Context, &Node, EMessageSeverity::Error,
						LOCTEXT("NoDescriptor", "@@ has no anim node type chosen.").ToString());
					return TInstancedStruct<FUAFAnimNodeDesc>();
				}

				TInstancedStruct<FUAFAnimNodeDesc> Compiled = Node.NodeData;
				uint8* CompiledMemory = Compiled.GetMutableMemory();

				// A descriptor gets to reject its own settings. This is how a Control Rig node refuses a
				// rig of the wrong kind, which nothing about the graph itself can judge
				if (Context.Log != nullptr)
				{
					FNodeValidationSink Sink(*Context.Log, &Node);
					Compiled.GetPtr()->Validate(Sink);
				}

				const TConstArrayView<FUAFChildNodeEntry> Entries = GetChildNodeEntries(Compiled.GetScriptStruct());
				for (const FUAFChildNodeEntry& Entry : Entries)
				{
					TInstancedStruct<FUAFAnimNodeDesc> Child = BuildFromPin(Node.GetInputPin(Entry.Name), Context);

					if (!Child.IsValid())
					{
						// warn for disconnected pose nodes
						ReportNodeIssue(Context, &Node,
							EMessageSeverity::Warning,
							FText::Format(
								LOCTEXT("EntryNotConnectedFormat", "@@ input '{0}' is not connected."),
								FText::FromName(Entry.Name)).ToString());
					}

					if (Entry.Kind == EUAFChildNodeEntryKind::DescEx)
					{
						FUAFAnimNodeDescEx& DescEx = *Entry.Property->ContainerPtrToValuePtr<FUAFAnimNodeDescEx>(CompiledMemory);
						if (Context.bBakeDescEx)
						{
							DescEx = FUAFAnimNodeDescEx::Make(Child, {});
						}
						else
						{
							DescEx = FUAFAnimNodeDescEx();
							SetBaseWithoutBaking(DescEx, Child);
						}
					}
					else
					{
						FInstancedStruct& Nested = *Entry.Property->ContainerPtrToValuePtr<FInstancedStruct>(CompiledMemory);

						// Every TInstancedStruct has the same layout, so the entry is written as the widest one. Its declared
						// base can be narrower, and a Get() on the entry asserts if the child is not of that base. The schema
						// refuses such a link, but an old graph or pasted text can still hold one. A null base takes any
						// descriptor, as in the schema
						if (Child.IsValid() && Entry.BaseStruct != nullptr && !Child.GetScriptStruct()->IsChildOf(Entry.BaseStruct))
						{
							ReportNodeIssue(Context, &Node, EMessageSeverity::Error,
								FText::Format(
									LOCTEXT("EntryWrongTypeFormat", "@@ input '{0}' takes a {1}, but a {2} is connected to it."),
									FText::FromName(Entry.Name),
									Entry.BaseStruct->GetDisplayNameText(),
									Child.GetScriptStruct()->GetDisplayNameText()).ToString());
							Nested.Reset();
						}
						else
						{
							Nested = static_cast<const FInstancedStruct&>(Child);
						}
					}
				}

				for (const FProperty* UnsupportedArray : GetUnsupportedChildArrays(Compiled.GetScriptStruct()))
				{
					ReportNodeIssue(Context, &Node, EMessageSeverity::Warning,
						FText::Format(
							LOCTEXT("UnsupportedChildArrayFormat", "@@ has a child list '{0}' that the graph cannot represent; its children were not compiled."),
							FText::FromName(UnsupportedArray->GetFName())).ToString());
				}

				return Compiled;
			}();
			Context.Stack.Pop(EAllowShrinking::No);

			Context.Memo.Add(&Node, Result);
			return Result;
		}

		// Sets the input kind of the asset from the Modifier Input nodes that the compile reached.
		// The kind follows EUAFAnimTreeInputKind, and IsModifierChain decides the Modifier kind.
		// A cooked build trusts the kind, so the compile sets Modifier only for a modifier chain.
		// A Modifier Input node that the compile did not reach reads nothing and gets a warning.
		// An anim tree can have only one Modifier Input node, so each Modifier Input node after the first gets an error.
		// The only Modifier Input node gets an error when it is not at the end of the modifier chain.
		static void ClassifyInputKind(UUAFAnimTreeEdGraph& Graph, UUAFAnimTree& Asset, const TInstancedStruct<FUAFAnimNodeDesc>& RootDesc, const FCompileContext& Context)
		{
			TArray<UUAFAnimTreeEdGraphNode*, TInlineAllocator<1>> CompiledInputNodes;

			for (UEdGraphNode* GraphNode : Graph.Nodes)
			{
				UUAFAnimTreeEdGraphNode* Node = Cast<UUAFAnimTreeEdGraphNode>(GraphNode);
				const UScriptStruct* DescStruct = Node != nullptr ? Node->NodeData.GetScriptStruct() : nullptr;
				if (DescStruct == nullptr || !DescStruct->IsChildOf(FUAFModifierInputNodeDesc::StaticStruct()))
				{
					continue;
				}

				// A node is missing from Memo when nothing connects it to the output.
				// The compile also drops some connected nodes, for example an input after the first of a disabled node.
				// Other examples are a branch under a node with no type, and a pose that feeds more than one input.
				if (!Context.Memo.Contains(Node))
				{
					ReportNodeIssue(*Context.Log, Node, EMessageSeverity::Warning,
						LOCTEXT("ModifierInputNotCompiled", "@@ is not part of the compiled tree, so the tree does not read the input pose of its host.").ToString());
					continue;
				}

				// A disabled leaf produces no pose.
				// The compile already warned about it.
				if (!Node->IsNodeEnabled())
				{
					continue;
				}

				if (!CompiledInputNodes.IsEmpty())
				{
					ReportNodeIssue(*Context.Log, Node, EMessageSeverity::Error,
						LOCTEXT("ModifierInputDuplicate", "@@ is a second Modifier Input node. An anim tree can have only one Modifier Input node.").ToString());
				}

				CompiledInputNodes.Add(Node);
			}

			if (CompiledInputNodes.IsEmpty())
			{
				Asset.InputKind = EUAFAnimTreeInputKind::Standalone;
			}
			else if (CompiledInputNodes.Num() == 1 && IsModifierChain(RootDesc))
			{
				Asset.InputKind = EUAFAnimTreeInputKind::Modifier;
			}
			else
			{
				// A second Modifier Input node already has its error.
				if (CompiledInputNodes.Num() == 1)
				{
					ReportNodeIssue(*Context.Log, CompiledInputNodes[0], EMessageSeverity::Error,
						LOCTEXT("ModifierInputNotOnChain", "@@ is not at the end of a chain of modifiers that starts at the output, so no node can play this anim tree.").ToString());
				}

				Asset.InputKind = EUAFAnimTreeInputKind::Invalid;
			}
		}
	}

	// An undo can restore the kind of the asset, because the compile that changed the kind ran in the transaction of the edit.
	// The asset registry tag then keeps the kind of the undone compile.
	bool IsRegistryInputKindStale(const UUAFAnimTree& Asset)
	{
		// Only the game thread updates the tag, and a transient object has no registry entry.
		if (!IsInGameThread() || !Asset.IsAsset())
		{
			return false;
		}

		const IAssetRegistry* AssetRegistry = IAssetRegistry::Get();
		FAssetData AssetData;
		if (AssetRegistry == nullptr
			|| AssetRegistry->TryGetAssetByObjectPath(FSoftObjectPath(&Asset), AssetData) != UE::AssetRegistry::EExists::Exists)
		{
			return false;
		}

		return UUAFAnimTree::GetInputKind(AssetData) != Asset.InputKind;
	}

	FGraphBuildResult BuildNodesFromDesc(UUAFAnimTreeEdGraph& Graph, const TInstancedStruct<FUAFAnimNodeDesc>& Desc)
	{
		FGraphBuildResult Result;
		Result.RootNode = Private::CreateNodeFromDesc(Graph, Desc, Result);
		return Result;
	}

	TInstancedStruct<FUAFAnimNodeDesc> ReadSubtreeAsDesc(UUAFAnimTreeEdGraphNode& RootNode, TArray<FString>& OutErrors)
	{
		Private::FCompileContext Context;
		Context.bBakeDescEx = false;

		TInstancedStruct<FUAFAnimNodeDesc> Desc = Private::BuildNode(RootNode, Context);
		OutErrors = MoveTemp(Context.Errors);
		return Desc;
	}

	FGraphBuildResult BuildNodesFromDescEx(UUAFAnimTreeEdGraph& Graph, const FUAFAnimNodeDescEx& DescEx)
	{
		FGraphBuildResult Result;

		// Everything is read from the baked node, which already has the modifiers nested one inside the next.
		TInstancedStruct<FUAFAnimNodeDesc> Baked = DescEx.Get();

		// Rebuild rather than trust the cached value. Every mutator and PostSerialize refresh it, so this should be a
		// no-op, but building into a separate copy is cheap and removes the assumption. Skipped when there is no
		// authored base to rebuild from, since that would bake an empty tree over a perfectly good cached one.
		if (DescEx.GetBase().IsValid())
		{
			FUAFAnimNodeDescEx Rebuilt;
			Rebuilt.Build(DescEx.GetBase(), DescEx.GetModifiers());
			Baked = Rebuilt.Get();
		}

		Result.RootNode = Private::CreateNodeFromDesc(Graph, Baked, Result);
		return Result;
	}

	void InitializeGraphFromNodeDesc(UUAFAnimTreeEdGraph& Graph, const UUAFAnimTree& Asset)
	{
		Graph.Modify();

		for (int32 NodeIndex = Graph.Nodes.Num() - 1; NodeIndex >= 0; --NodeIndex)
		{
			if (!Graph.Nodes[NodeIndex]->IsA<UUAFAnimTreeEdGraphOutputNode>())
			{
				RemoveNodeFromGraph(*Graph.Nodes[NodeIndex]);
			}
		}

		UUAFAnimTreeEdGraphOutputNode* OutputNode = Graph.FindOutputNode();
		if (OutputNode == nullptr)
		{
			Graph.GetSchema()->CreateDefaultNodesForGraph(Graph);
			OutputNode = Graph.FindOutputNode();
		}

		const FGraphBuildResult Result = BuildNodesFromDescEx(Graph, Asset.NodeDesc);
		if (Result.RootNode != nullptr && OutputNode != nullptr)
		{
			if (UEdGraphPin* ResultPin = OutputNode->GetInputPin())
			{
				ResultPin->MakeLinkTo(Result.RootNode->GetOutputPin());
			}
		}

		Graph.NotifyGraphChanged();
	}

	FUAFAnimTreeGraphEditorHooks::FOnCompilerMessagesChanged FUAFAnimTreeGraphEditorHooks::OnCompilerMessagesChanged;
	FUAFAnimTreeGraphEditorHooks::FOnInputKindChanged FUAFAnimTreeGraphEditorHooks::OnInputKindChanged;
	FUAFAnimTreeGraphEditorHooks::FLayoutGraph FUAFAnimTreeGraphEditorHooks::LayoutGraph;
	FUAFAnimTreeGraphEditorHooks::FLayoutSubtreeInPlace FUAFAnimTreeGraphEditorHooks::LayoutSubtreeInPlace;
	FUAFAnimTreeGraphEditorHooks::FGetSelectionBounds FUAFAnimTreeGraphEditorHooks::GetSelectionBounds;
	FUAFAnimTreeGraphEditorHooks::FGetSelectedNodes FUAFAnimTreeGraphEditorHooks::GetSelectedNodes;
	FUAFAnimTreeGraphEditorHooks::FFocusNodes FUAFAnimTreeGraphEditorHooks::FocusNodes;
	FUAFAnimTreeGraphEditorHooks::FGetMeasuredNodeSize FUAFAnimTreeGraphEditorHooks::GetMeasuredNodeSize;
	FUAFAnimTreeGraphEditorHooks::FExportNodesToText FUAFAnimTreeGraphEditorHooks::ExportNodesToText;
	FUAFAnimTreeGraphEditorHooks::FPasteText FUAFAnimTreeGraphEditorHooks::PasteText;

	FUAFAnimNodeDescFactoryBridge::FIsAssetSupported FUAFAnimNodeDescFactoryBridge::IsAssetSupported;
	FUAFAnimNodeDescFactoryBridge::FMakeDescFromAsset FUAFAnimNodeDescFactoryBridge::MakeDescFromAsset;
	FUAFAnimNodeDescFactoryBridge::FSpawnAssetRefusedNotification FUAFAnimNodeDescFactoryBridge::SpawnAssetRefusedNotification;
	FUAFAnimNodeDescFactoryBridge::FGetAssetRefusedReason FUAFAnimNodeDescFactoryBridge::GetAssetRefusedReason;

	bool FUAFAnimNodeDescFactoryBridge::CanMakeNodeFromAsset(const UObject* Asset)
	{
		return Asset != nullptr && IsAssetSupported.IsBound() && IsAssetSupported.Execute(Asset);
	}

	TInstancedStruct<FUAFAnimNodeDesc> FUAFAnimNodeDescFactoryBridge::MakeDesc(UObject* Asset, const TInstancedStruct<FUAFAnimNodeDesc>& CurrentDesc)
	{
		if (!CanMakeNodeFromAsset(Asset) || !MakeDescFromAsset.IsBound())
		{
			return TInstancedStruct<FUAFAnimNodeDesc>();
		}

		return MakeDescFromAsset.Execute(Asset, CurrentDesc);
	}

	void SelectNodes(UUAFAnimTreeEdGraph& Graph, const TArray<UUAFAnimTreeEdGraphNode*>& Nodes)
	{
		if (Nodes.IsEmpty())
		{
			return;
		}

		TSet<const UEdGraphNode*> Selection;
		Selection.Reserve(Nodes.Num());
		for (const UUAFAnimTreeEdGraphNode* Node : Nodes)
		{
			Selection.Add(Node);
		}

		// Selection belongs to the panel, not the graph, and SGraphPanel only acts on a select action that claims to
		// be user invoked - hence bFromUI. Passing false here silently does nothing.
		Graph.SelectNodeSet(Selection, /*bFromUI*/ true);
	}

	UUAFAnimTreeEdGraphNode* CreateNodeForAsset(UUAFAnimTreeEdGraph& Graph, UObject* Asset, const FVector2f& Location)
	{
		return CreateNodeForDesc(Graph, FUAFAnimNodeDescFactoryBridge::MakeDesc(Asset, TInstancedStruct<FUAFAnimNodeDesc>()), Location);
	}

	UUAFAnimTreeEdGraphNode* CreateNodeForDesc(UUAFAnimTreeEdGraph& Graph, const TInstancedStruct<FUAFAnimNodeDesc>& Desc, const FVector2f& Location)
	{
		if (!Desc.IsValid())
		{
			return nullptr;
		}

		FGraphNodeCreator<UUAFAnimTreeEdGraphNode> NodeCreator(Graph);
		UUAFAnimTreeEdGraphNode* Node = NodeCreator.CreateNode(/*bSelectNewNode*/ false);
		Node->NodeData = Desc;
		NodeCreator.Finalize();

		Node->NodePosX = FMath::RoundToInt(Location.X);
		Node->NodePosY = FMath::RoundToInt(Location.Y);

		return Node;
	}

	TSharedPtr<IAssetReferenceFilter> MakeGraphReferenceFilter(const UEdGraph* Graph)
	{
		if (GEditor == nullptr || Graph == nullptr)
		{
			return nullptr;
		}

		// The referencing asset is the anim tree, not the graph: the graph is a subobject of the asset's editor data.
		FAssetReferenceFilterContext FilterContext;
		FilterContext.AddReferencingAsset(FAssetData(Graph->GetOutermostObject()));

		return GEditor->MakeAssetReferenceFilter(FilterContext);
	}

	bool CanReferenceAsset(const TSharedPtr<IAssetReferenceFilter>& Filter, const FAssetData& AssetData, FText* OutFailureReason)
	{
		return !Filter.IsValid() || Filter->PassesFilter(AssetData, OutFailureReason);
	}

	void RemoveNodeFromGraph(UEdGraphNode& Node)
	{
		UEdGraph* Graph = Node.GetGraph();
		if (Graph == nullptr)
		{
			return;
		}

		Graph->Modify();
		Node.Modify();
		Node.BreakAllNodeLinks();
		Graph->RemoveNode(&Node);

		// Recorded in whatever transaction recorded the removal, so that an undo restores both
		const ERenameFlags RenameFlags = REN_DontCreateRedirectors | (GUndo != nullptr ? REN_None : REN_NonTransactional);
		Node.Rename(nullptr, GetTransientPackage(), RenameFlags);
	}

	void RemoveNodePreservingConnections(UUAFAnimTreeEdGraphNode& Node)
	{
		UEdGraph* Graph = Node.GetGraph();
		if (Graph == nullptr)
		{
			return;
		}

		UEdGraphPin* OutputPin = Node.GetOutputPin();
		UEdGraphPin* ConsumerPin = (OutputPin != nullptr && !OutputPin->LinkedTo.IsEmpty()) ? OutputPin->LinkedTo[0] : nullptr;

		TArray<UEdGraphPin*> InputPins;
		Node.GetInputPins(InputPins);

		UEdGraphPin* ChildPin = nullptr;
		for (const UEdGraphPin* InputPin : InputPins)
		{
			if (!InputPin->LinkedTo.IsEmpty())
			{
				ChildPin = InputPin->LinkedTo[0];
				break;
			}
		}

		RemoveNodeFromGraph(Node);

		// Both ends survived the node in the middle, so join them up.
		if (ChildPin != nullptr && ConsumerPin != nullptr)
		{
			ChildPin->MakeLinkTo(ConsumerPin);
		}
	}

	bool ApplyNodeDesc(UUAFAnimTreeEdGraphNode& Node, const TInstancedStruct<FUAFAnimNodeDesc>& Desc)
	{
		if (!Desc.IsValid())
		{
			return false;
		}

		const bool bDescTypeChanged = Desc.GetScriptStruct() != Node.NodeData.GetScriptStruct();

		Node.Modify();
		Node.NodeData = Desc;
		Node.SanitizeChildNodeEntries();

		// Only when the type changed, since a different type can declare different child node entries. Rebuilding pins
		// leaves the open panel holding widgets for pins that no longer exist, so it has to be told to rebuild too.
		if (bDescTypeChanged)
		{
			Node.ReconstructNode();

			if (UEdGraph* Graph = Node.GetGraph())
			{
				Graph->NotifyGraphChanged();
			}
		}

		Node.MarkGraphModifiedForCompile();

		return true;
	}

	bool CompileGraphToNodeDesc(UUAFAnimTreeEdGraph& Graph, UUAFAnimTree& Asset, FCompilerResultsLog& Log, ECompileReason Reason)
	{
		// we may want to use UncookedOnly::FCompilationScope in future for logging output etc.
		
		for (UEdGraphNode* Node : Graph.Nodes)
		{
			if (UUAFAnimTreeEdGraphNode* AnimNode = Cast<UUAFAnimTreeEdGraphNode>(Node))
			{
				AnimNode->ClearCompilerMessages();
			}
			else
			{
				Node->bHasCompilerMessage = false;
				Node->ErrorType = EMessageSeverity::Info;
				Node->ErrorMsg.Reset();
			}
		}

		UUAFAnimTreeEdGraphOutputNode* OutputNode = Graph.FindOutputNode();
		if (OutputNode == nullptr)
		{
			Log.Warning(*LOCTEXT("MissingOutputNode", "Anim tree graph has no Output node; it has been recreated.").ToString());
			Graph.GetSchema()->CreateDefaultNodesForGraph(Graph);
			OutputNode = Graph.FindOutputNode();
		}

		Private::FCompileContext Context;
		Context.Log = &Log;

		const int32 ErrorsBefore = Log.NumErrors;
		TInstancedStruct<FUAFAnimNodeDesc> RootDesc = OutputNode != nullptr
			? Private::BuildFromPin(OutputNode->GetInputPin(), Context)
			: TInstancedStruct<FUAFAnimNodeDesc>();

		if (!RootDesc.IsValid() && Log.NumErrors == ErrorsBefore)
		{
			Private::ReportNodeIssue(Log, OutputNode, EMessageSeverity::Warning,
				LOCTEXT("EmptyGraph", "@@ has nothing connected, so this anim tree will produce a null pose.").ToString());
		}

		Asset.Modify();
		// Make writes the baked node and the editor-only base and modifier fields together, so the result survives
		// the PostSerialize refresh on load unchanged.
		Asset.NodeDesc = FUAFAnimNodeDescEx::Make(RootDesc, {});

		// The kind holds even when other errors occur, because the nodes that play the tree check the kind again at runtime.
		const EUAFAnimTreeInputKind PreviousInputKind = Asset.InputKind;
		Private::ClassifyInputKind(Graph, Asset, RootDesc, Context);

		Graph.bModifiedSinceCompile = false;

		// Messages were just replaced wholesale; the editor module refreshes the badges on any open panel through this.
		FUAFAnimTreeGraphEditorHooks::OnCompilerMessagesChanged.ExecuteIfBound(Graph);

		// The listeners update the editor and the asset registry, which only the game thread may touch.
		if (IsInGameThread() && (Asset.InputKind != PreviousInputKind || IsRegistryInputKindStale(Asset)))
		{
			FUAFAnimTreeGraphEditorHooks::OnInputKindChanged.Broadcast(Asset, Reason);
		}

		return Log.NumErrors == ErrorsBefore;
	}
}

#undef LOCTEXT_NAMESPACE
