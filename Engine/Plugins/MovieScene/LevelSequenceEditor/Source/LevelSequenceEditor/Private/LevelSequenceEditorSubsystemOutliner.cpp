// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "LevelSequenceEditorSubsystem.h"

#include "Algo/Reverse.h"
#include "Containers/Map.h"
#include "Containers/Set.h"
#include "Filters/Filters/SequencerTrackFilter_HideIsolate.h"
#include "Filters/ISequencerTrackFilters.h"
#include "ISequencer.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "LevelSequenceEditorScriptingAccess.h"
#include "Misc/Guid.h"
#include "MVVM/Extensions/IDeactivatableExtension.h"
#include "MVVM/Extensions/IGroupableExtension.h"
#include "MVVM/Extensions/ILockableExtension.h"
#include "MVVM/Extensions/IMutableExtension.h"
#include "MVVM/Extensions/IObjectBindingExtension.h"
#include "MVVM/Extensions/IOutlinerExtension.h"
#include "MVVM/Extensions/IPinnableExtension.h"
#include "MVVM/Extensions/ISelectableExtension.h"
#include "MVVM/Extensions/ISoloableExtension.h"
#include "MVVM/Extensions/ISortableExtension.h"
#include "MVVM/Extensions/ITrackAreaExtension.h"
#include "MVVM/Extensions/ITrackRowExtension.h"
#include "MVVM/ViewModels/SectionModel.h"
#include "MVVM/ViewModels/ChannelModel.h"
#include "MVVM/ViewModels/SequencerEditorViewModel.h"
#include "MovieScene.h"
#include "MovieSceneSequence.h"
#include "MovieSceneSequenceID.h"
#include "ScopedTransaction.h"
#include "Scripting/OutlinerScriptingObject.h"
#include "Scripting/SequencerModuleScriptingLayer.h"
#include "Scripting/ViewModelScriptingStruct.h"
#include "SequencerCommonHelpers.h"
#include "Templates/Invoke.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "LevelSequenceEditor"

namespace UE::LevelSequenceEditor::OutlinerTools::Private
{
	using FNode = FSequencerViewModelScriptingStruct;
	using FHandle = FLevelSequenceOutlinerNodeHandle;
	using FGetNodes = TArray<FNode> (USequencerOutlinerScriptingObject::*)();
	using FSetNodes = void (USequencerOutlinerScriptingObject::*)(const TArray<FNode>&, bool);

	enum class ENodeCapability
	{
		Outliner,
		Selectable,
		Mutable,
		Soloable,
		Deactivatable,
		Lockable,
		Pinnable,
		Groupable,
		Sortable,
	};

	struct FContext
	{
		TSharedPtr<ISequencer> Sequencer;
		USequencerOutlinerScriptingObject* Outliner = nullptr;
		FString SessionId;
		FString RootSequencePath;
		FString FocusedSequencePath;
		int64 FocusedTemplateId = 0;
	};

	struct FNodeEntry
	{
		FString Path;
		FNode Node;
		int32 ParentIndex = INDEX_NONE;
	};

	struct FNodeTree
	{
		TArray<FNodeEntry> Entries;
		TMap<FString, int32> IndexByPath;
		/** Paths shared by more than one node. Handles cannot address these nodes, so listings omit them. */
		TSet<FString> AmbiguousPaths;

		bool IsAddressable(const FNodeEntry& Entry) const
		{
			return !Entry.Path.IsEmpty() && !AmbiguousPaths.Contains(Entry.Path);
		}
	};

	using UE::LevelSequenceEditor::Private::GetScriptableMovieScene;
	using UE::LevelSequenceEditor::Private::RaiseScriptingError;

	bool GetContext(FContext& Context, bool bRequireWritable = false)
	{
		const TSharedPtr<ISequencer> Sequencer = ULevelSequenceEditorBlueprintLibrary::GetCurrentSequencer();
		if (!Sequencer || !Sequencer->GetRootMovieSceneSequence() || !Sequencer->GetFocusedMovieSceneSequence())
		{
			RaiseScriptingError(TEXT("No Level Sequence is open in Sequencer."));
			return false;
		}
		if (!GetScriptableMovieScene(Sequencer->GetRootMovieSceneSequence(), bRequireWritable, TEXT("root level sequence"))
			|| !GetScriptableMovieScene(Sequencer->GetFocusedMovieSceneSequence(), bRequireWritable, TEXT("focused level sequence")))
		{
			return false;
		}

		const TSharedPtr<UE::Sequencer::FSequencerEditorViewModel> ViewModel = Sequencer->GetViewModel();
		USequencerModuleScriptingLayer* ScriptingLayer = ViewModel
			? Cast<USequencerModuleScriptingLayer>(ViewModel->GetScriptingLayer()) : nullptr;
		Context.Outliner = ScriptingLayer ? ScriptingLayer->Outliner.Get() : nullptr;
		if (!IsValid(Context.Outliner))
		{
			RaiseScriptingError(TEXT("The active Sequencer outliner is unavailable."));
			return false;
		}

		// A weak reference makes a handle from a closed editor invalid even if a later
		// editor happens to reuse the same sequence paths and node paths.
		static TWeakPtr<ISequencer> SessionSequencer;
		static FGuid SessionId;
		if (SessionSequencer.Pin() != Sequencer)
		{
			SessionSequencer = Sequencer;
			SessionId = FGuid::NewGuid();
		}

		Context.Sequencer = Sequencer;
		Context.SessionId = SessionId.ToString(EGuidFormats::DigitsWithHyphens);
		Context.RootSequencePath = Sequencer->GetRootMovieSceneSequence()->GetPathName();
		Context.FocusedSequencePath = Sequencer->GetFocusedMovieSceneSequence()->GetPathName();
		Context.FocusedTemplateId = static_cast<int64>(Sequencer->GetFocusedTemplateID().GetInternalValue());
		return true;
	}

	FNodeTree BuildTree(const FContext& Context)
	{
		FNodeTree Tree;
		const FNode Root = Context.Outliner->GetRootNode();
		if (!Root.WeakViewModel.Pin())
		{
			return Tree;
		}

		TArray<FNodeEntry> Pending;
		for (const FNode& Node : Context.Outliner->GetChildren(Root))
		{
			Pending.Add({ USequencerViewModelStructExtensions::GetPath(Node), Node });
		}
		Algo::Reverse(Pending);
		while (!Pending.IsEmpty())
		{
			FNodeEntry Entry = Pending.Pop(EAllowShrinking::No);
			const FString& Path = Entry.Path;
			int32 ParentIndex = Entry.ParentIndex;
			if (!Path.IsEmpty())
			{
				if (Tree.IndexByPath.Contains(Path))
				{
					Tree.AmbiguousPaths.Add(Path);
				}
				else
				{
					Tree.IndexByPath.Add(Path, Tree.Entries.Num());
				}
				ParentIndex = Tree.Entries.Add(Entry);
			}

			TArray<FNode> Children = Context.Outliner->GetChildren(Entry.Node);
			Algo::Reverse(Children);
			for (const FNode& Child : Children)
			{
				Pending.Add({ USequencerViewModelStructExtensions::GetPath(Child), Child, ParentIndex });
			}
		}
		return Tree;
	}

	FHandle MakeHandle(const FContext& Context, const FNodeEntry& Entry)
	{
		FHandle Handle;
		Handle.SessionId = Context.SessionId;
		Handle.RootSequencePath = Context.RootSequencePath;
		Handle.FocusedSequencePath = Context.FocusedSequencePath;
		Handle.FocusedTemplateId = Context.FocusedTemplateId;
		Handle.NodePath = Entry.Path;
		Handle.NodeType = Entry.Node.Type.ToString();
		Handle.Label = USequencerViewModelStructExtensions::GetLabel(Entry.Node);
		return Handle;
	}

	template<typename ExtensionType>
	bool HasExtension(const FNode& Node)
	{
		UE::Sequencer::TViewModelPtr<ExtensionType> Extension = Node.WeakViewModel.ImplicitPin();
		return static_cast<bool>(Extension);
	}

	bool SupportsCapability(const FNode& Node, ENodeCapability Capability)
	{
		using namespace UE::Sequencer;
		switch (Capability)
		{
		case ENodeCapability::Outliner:
			return HasExtension<IOutlinerExtension>(Node);
		case ENodeCapability::Selectable:
		{
			TViewModelPtr<ISelectableExtension> Selectable = Node.WeakViewModel.ImplicitPin();
			return !Selectable || EnumHasAnyFlags(Selectable->IsSelectable(), ESelectionIntent::PersistentSelection);
		}
		case ENodeCapability::Mutable:
			return HasExtension<IMutableExtension>(Node);
		case ENodeCapability::Soloable:
			return HasExtension<ISoloableExtension>(Node);
		case ENodeCapability::Deactivatable:
			return HasExtension<IDeactivatableExtension>(Node);
		case ENodeCapability::Lockable:
			return HasExtension<ILockableExtension>(Node);
		case ENodeCapability::Pinnable:
			return HasExtension<IPinnableExtension>(Node);
		case ENodeCapability::Groupable:
			// What the Add to Group menu offers: folders, object bindings and tracks, plus the rows of a multi-row track
			return HasExtension<IGroupableExtension>(Node) || HasExtension<ITrackRowExtension>(Node);
		case ENodeCapability::Sortable:
			return HasExtension<ISortableExtension>(Node);
		}
		return false;
	}

	bool ResolveNodes(const FContext& Context, const FNodeTree& Tree, const TArray<FHandle>& Handles, ENodeCapability Capability, TArray<FNode>& Nodes)
	{
		Nodes.Reserve(Handles.Num());
		for (const FHandle& Handle : Handles)
		{
			if (Handle.SessionId != Context.SessionId || Handle.RootSequencePath != Context.RootSequencePath ||
				Handle.FocusedSequencePath != Context.FocusedSequencePath || Handle.FocusedTemplateId != Context.FocusedTemplateId)
			{
				RaiseScriptingError(TEXT("Outliner handle belongs to a different editor session or focused sequence."));
				return false;
			}
			if (Handle.NodePath.IsEmpty() || Tree.AmbiguousPaths.Contains(Handle.NodePath))
			{
				RaiseScriptingError(FString::Printf(TEXT("Outliner node path '%s' is empty or ambiguous."), *Handle.NodePath));
				return false;
			}
			const int32* Index = Tree.IndexByPath.Find(Handle.NodePath);
			if (!Index)
			{
				RaiseScriptingError(FString::Printf(TEXT("Outliner node path '%s' no longer exists."), *Handle.NodePath));
				return false;
			}
			const FNode& Node = Tree.Entries[*Index].Node;
			if (Handle.NodeType != Node.Type.ToString() || !SupportsCapability(Node, Capability))
			{
				RaiseScriptingError(FString::Printf(TEXT("Outliner node '%s' has changed type or does not support this operation."), *Handle.NodePath));
				return false;
			}
			Nodes.Add(Node);
		}
		return true;
	}

	bool ResolveNodes(const FContext& Context, const TArray<FHandle>& Handles, ENodeCapability Capability, TArray<FNode>& Nodes)
	{
		return ResolveNodes(Context, BuildTree(Context), Handles, Capability, Nodes);
	}

	/** Handles for the nodes that have a unique path in Tree; nodes no handle can address are omitted. */
	TArray<FHandle> ConvertNodes(const FContext& Context, const FNodeTree& Tree, const TArray<FNode>& Nodes)
	{
		TArray<FHandle> Handles;
		Handles.Reserve(Nodes.Num());
		for (const FNode& Node : Nodes)
		{
			const FString Path = USequencerViewModelStructExtensions::GetPath(Node);
			const int32* Index = Tree.IndexByPath.Find(Path);
			if (Index && Tree.IsAddressable(Tree.Entries[*Index]) && Tree.Entries[*Index].Node.WeakViewModel == Node.WeakViewModel)
			{
				Handles.Add(MakeHandle(Context, Tree.Entries[*Index]));
			}
		}
		return Handles;
	}

	TArray<FHandle> ConvertNodes(const FContext& Context, const TArray<FNode>& Nodes)
	{
		return ConvertNodes(Context, BuildTree(Context), Nodes);
	}

	bool ResolvePaths(const FContext& Context, const TArray<FString>& Paths, TArray<FNode>& OutNodes)
	{
		const FNodeTree Tree = BuildTree(Context);
		for (const FString& Path : Paths)
		{
			const int32* Index = Tree.IndexByPath.Find(Path);
			if (!Index || Tree.AmbiguousPaths.Contains(Path))
			{
				RaiseScriptingError(FString::Printf(TEXT("Outliner node path '%s' is missing or ambiguous."), *Path));
				return false;
			}
			OutNodes.Add(Tree.Entries[*Index].Node);
		}
		return true;
	}

	/**
	 * Expand or collapse the nodes at Paths, one at a time. Expanding a node can rebuild the view models below it, so a
	 * node whose view model has gone is looked up again in a fresh tree. Collapsing goes children first, since
	 * collapsing a parent can remove its children before they are reached.
	 */
	void SetExpansionByPaths(const FContext& Context, FNodeTree Tree, const TArray<FString>& Paths, bool bExpanded)
	{
		TArray<FString> OrderedPaths = Paths;
		if (!bExpanded)
		{
			OrderedPaths.Sort([&Tree](const FString& A, const FString& B)
			{
				const int32* IndexA = Tree.IndexByPath.Find(A);
				const int32* IndexB = Tree.IndexByPath.Find(B);
				return (IndexA ? *IndexA : INDEX_NONE) > (IndexB ? *IndexB : INDEX_NONE);
			});
		}
		for (const FString& Path : OrderedPaths)
		{
			const int32* Index = Tree.IndexByPath.Find(Path);
			if (Index && !Tree.Entries[*Index].Node.WeakViewModel.Pin())
			{
				Tree = BuildTree(Context);
				Index = Tree.IndexByPath.Find(Path);
			}
			if (Index)
			{
				Context.Outliner->SetExpansion({ Tree.Entries[*Index].Node }, bExpanded);
			}
		}
	}

	bool ApplyState(const TArray<FHandle>& Handles, bool bValue, ENodeCapability Capability, FSetNodes Method, bool bRequireWritable = true)
	{
		FContext Context;
		if (!GetContext(Context, bRequireWritable))
		{
			return false;
		}
		TArray<FNode> Nodes;
		if (!ResolveNodes(Context, Handles, Capability, Nodes))
		{
			return false;
		}
		(Context.Outliner->*Method)(Nodes, bValue);
		return true;
	}

	TArray<FHandle> GetState(FGetNodes Method)
	{
		FContext Context;
		if (!GetContext(Context))
		{
			return {};
		}
		return ConvertNodes(Context, (Context.Outliner->*Method)());
	}

	using FOutlinerRow = Sequencer::TViewModelPtr<UE::Sequencer::IOutlinerExtension>;
	using FOutlinerRowSet = TSet<Sequencer::TWeakViewModelPtr<Sequencer::IOutlinerExtension>>;

	/** The hide/isolate filter of the Sequencer InContext was taken from */
	static TSharedRef<FSequencerTrackFilter_HideIsolate> GetHideIsolateFilter(const FContext& InContext)
	{
		return InContext.Sequencer->GetFilterInterface()->GetHideIsolateFilter();
	}

	/** Resolves InHandles to outliner rows and passes them to InApply with the hide/isolate filter. Raises and applies nothing when any handle fails to resolve. */
	static bool ApplyHideIsolate(const TArray<FHandle>& InHandles, const TFunctionRef<void(FSequencerTrackFilter_HideIsolate&, const FOutlinerRowSet&)> InApply)
	{
		FContext Context;
		if (!GetContext(Context))
		{
			return false;
		}

		TArray<FNode> Nodes;
		if (!ResolveNodes(Context, InHandles, ENodeCapability::Outliner, Nodes))
		{
			return false;
		}

		FOutlinerRowSet Rows;
		Rows.Reserve(Nodes.Num());
		for (const FNode& Node : Nodes)
		{
			if (const FOutlinerRow Row = Node.WeakViewModel.ImplicitPin())
			{
				Rows.Add(Row);
			}
		}

		InApply(*GetHideIsolateFilter(Context), Rows);

		return true;
	}

	using FIsDirectlySet = bool (FSequencerTrackFilter_HideIsolate::*)(const FOutlinerRow&) const;

	/** Handles for the addressable nodes the hide/isolate filter reports set themselves through InIsDirectlySet, leaving out descendants hidden or isolated through an ancestor */
	static TArray<FHandle> GetNodesDirectlySet(const FContext& InContext, const FIsDirectlySet InIsDirectlySet)
	{
		const TSharedRef<FSequencerTrackFilter_HideIsolate> Filter = GetHideIsolateFilter(InContext);
		const FNodeTree Tree = BuildTree(InContext);

		TArray<FHandle> Handles;
		for (const FNodeEntry& Entry : Tree.Entries)
		{
			const FOutlinerRow Row = Entry.Node.WeakViewModel.ImplicitPin();
			if (Row.IsValid()
				&& Tree.IsAddressable(Entry)
				&& Invoke(InIsDirectlySet, Filter.Get(), Row))
			{
				Handles.Add(MakeHandle(InContext, Entry));
			}
		}

		return Handles;
	}

	/** The focused movie scene when InGroup is one of its Sequencer Groups, otherwise null after raising */
	static UMovieScene* GetMovieSceneOfNodeGroup(const FContext& InContext, UMovieSceneNodeGroup* const InGroup)
	{
		if (!InGroup)
		{
			RaiseScriptingError(TEXT("A Sequencer Group is required."));
			return nullptr;
		}

		UMovieScene* const MovieScene = InContext.Sequencer->GetFocusedMovieSceneSequence()->GetMovieScene();
		if (!MovieScene->GetNodeGroups().Contains(InGroup))
		{
			RaiseScriptingError(TEXT("The group is not a Sequencer Group of the focused sequence."));
			return nullptr;
		}

		return MovieScene;
	}

	/** Trims InName as the Group Manager trims a committed name, raising when nothing is left */
	static bool TrimNodeGroupName(const FName InName, FName& OutName)
	{
		const FString Trimmed = InName.ToString().TrimStartAndEnd();
		if (InName.IsNone() || Trimmed.IsEmpty())
		{
			RaiseScriptingError(TEXT("A Sequencer Group name must not be empty or blank."));
			return false;
		}

		OutName = FName(*Trimmed);

		return true;
	}

	/** Adds the nodes InHandles resolve to in InGroup, or removes them from it, in one transaction recorded only when a membership changes. Raises and changes nothing when any handle fails to resolve. */
	static void EditNodeGroupMembers(UMovieSceneNodeGroup* const InGroup, const TArray<FHandle>& InHandles, const bool bInAdd)
	{
		FContext Context;
		if (!GetContext(Context, true) || !GetMovieSceneOfNodeGroup(Context, InGroup))
		{
			return;
		}

		TArray<FNode> Nodes;
		if (!ResolveNodes(Context, InHandles, bInAdd ? ENodeCapability::Groupable : ENodeCapability::Outliner, Nodes))
		{
			return;
		}

		TArray<FString> Paths;
		for (const FHandle& Handle : InHandles)
		{
			if (InGroup->ContainsNode(Handle.NodePath) != bInAdd)
			{
				Paths.AddUnique(Handle.NodePath);
			}
		}

		if (Paths.IsEmpty())
		{
			return;
		}

		const FText TransactionText = bInAdd
			? LOCTEXT("AddNodesToNodeGroup", "Add Nodes to Group")
			: LOCTEXT("RemoveNodesFromNodeGroup", "Remove Items From Group");
		const FScopedTransaction Transaction(TransactionText);

		for (const FString& Path : Paths)
		{
			if (bInAdd)
			{
				InGroup->AddNode(Path);
			}
			else
			{
				InGroup->RemoveNode(Path);
			}
		}
	}

	/** Resolves InHandles to outliner rows and sorts them through the Sequencer.
	 * Raises and sorts nothing when the sequence is not writable, a handle fails to resolve or names a node that cannot be sorted, or a node is under a binding. */
	static void SortRows(const TArray<FHandle>& InHandles, const bool bInSortByItemOrder, const bool bInDescending)
	{
		constexpr bool bRequireWritable = true;
		FContext Context;
		if (!GetContext(Context, bRequireWritable))
		{
			return;
		}

		TArray<FNode> Nodes;
		if (!ResolveNodes(Context, InHandles, ENodeCapability::Sortable, Nodes))
		{
			return;
		}

		TArray<FOutlinerRow> Rows;
		Rows.Reserve(Nodes.Num());
		for (const FNode& Node : Nodes)
		{
			const FOutlinerRow Row = Node.WeakViewModel.ImplicitPin();
			if (!Row.IsValid())
			{
				continue;
			}

			// A binding orders its children by type and label before their sorting order, so a sort there would change nothing
			if (Row.AsModel()->FindAncestorOfType<UE::Sequencer::IObjectBindingExtension>().IsValid())
			{
				RaiseScriptingError(FString::Printf(TEXT("Outliner node '%s' is under a binding, whose children keep their type and label order."), *USequencerViewModelStructExtensions::GetPath(Node)));
				return;
			}

			Rows.Add(Row);
		}

		SequencerHelpers::SortOutlinerItems(*Context.Sequencer, Rows, bInSortByItemOrder, bInDescending);
	}

} // namespace UE::LevelSequenceEditor::OutlinerTools::Private

TArray<FLevelSequenceOutlinerNodeHandle> ULevelSequenceEditorSubsystem::GetOutlinerNodes() const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	FContext Context;
	if (!GetContext(Context))
	{
		return {};
	}
	const FNodeTree Tree = BuildTree(Context);
	TArray<FHandle> Handles;
	Handles.Reserve(Tree.Entries.Num());
	for (const FNodeEntry& Entry : Tree.Entries)
	{
		if (Tree.IsAddressable(Entry))
		{
			Handles.Add(MakeHandle(Context, Entry));
		}
	}
	return Handles;
}

TArray<FString> ULevelSequenceEditorSubsystem::GetOutlinerPaths() const
{
	TArray<FString> Paths;
	for (const FLevelSequenceOutlinerNodeHandle& Node : GetOutlinerNodes())
	{
		Paths.Add(Node.NodePath);
	}
	return Paths;
}

int32 ULevelSequenceEditorSubsystem::SetNodesExpandedByPath(const TArray<FString>& Paths, bool bExpanded)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	FContext Context;
	TArray<FNode> Nodes;
	if (!GetContext(Context) || !ResolvePaths(Context, Paths, Nodes))
	{
		return 0;
	}
	SetExpansionByPaths(Context, BuildTree(Context), Paths, bExpanded);
	return Nodes.Num();
}

bool ULevelSequenceEditorSubsystem::IsNodeExpandedByPath(const FString& Path) const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	FContext Context;
	TArray<FNode> Nodes;
	return GetContext(Context) && ResolvePaths(Context, { Path }, Nodes) && Context.Outliner->IsExpanded(Nodes[0]);
}

int32 ULevelSequenceEditorSubsystem::ExpandAllOutlinerNodes(bool bExpanded)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	FContext Context;
	if (!GetContext(Context))
	{
		return 0;
	}
	FNodeTree Tree = BuildTree(Context);
	int32 NumUpdated = 0;
	if (!bExpanded)
	{
		// Rows are listed parents first, so walking backwards collapses every row before the parent that would hide it.
		// Collapsing a row only rebuilds rows after it, which are already done.
		for (int32 Index = Tree.Entries.Num() - 1; Index >= 0; --Index)
		{
			if (Tree.Entries[Index].Node.WeakViewModel.Pin())
			{
				Context.Outliner->SetExpansion({ Tree.Entries[Index].Node }, false);
				++NumUpdated;
			}
		}
		return NumUpdated;
	}

	// Expanding a row can add the rows below it, so repeat until a pass leaves the row count alone.
	int32 PreviousNumRows = INDEX_NONE;
	// Each pass reaches at least one more level of rows; the cap only guards against a row that never settles.
	constexpr int32 MaxPasses = 16;
	for (int32 Pass = 0; Pass < MaxPasses && Tree.Entries.Num() != PreviousNumRows; ++Pass)
	{
		PreviousNumRows = Tree.Entries.Num();
		NumUpdated = 0;
		for (int32 Index = 0; Index < Tree.Entries.Num(); ++Index)
		{
			if (!Tree.Entries[Index].Node.WeakViewModel.Pin())
			{
				// An earlier row rebuilt the rows below it. Rows are listed parents first, so the rebuilt rows start here.
				Tree = BuildTree(Context);
				if (!Tree.Entries.IsValidIndex(Index) || !Tree.Entries[Index].Node.WeakViewModel.Pin())
				{
					continue;
				}
			}
			Context.Outliner->SetExpansion({ Tree.Entries[Index].Node }, bExpanded);
			++NumUpdated;
		}
		Tree = BuildTree(Context);
	}
	return NumUpdated;
}

TArray<FLevelSequenceOutlinerTreeNode> ULevelSequenceEditorSubsystem::GetOutlinerTree() const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	FContext Context;
	if (!GetContext(Context))
	{
		return {};
	}
	const FNodeTree Tree = BuildTree(Context);
	TArray<FLevelSequenceOutlinerTreeNode> Snapshot;
	Snapshot.Reserve(Tree.Entries.Num());
	for (const FNodeEntry& Entry : Tree.Entries)
	{
		FLevelSequenceOutlinerTreeNode& TreeNode = Snapshot.AddDefaulted_GetRef();
		TreeNode.Node = MakeHandle(Context, Entry);
		TreeNode.ParentIndex = Entry.ParentIndex;
		TreeNode.bIsPathAmbiguous = !Tree.IsAddressable(Entry);
	}
	return Snapshot;
}

TArray<FLevelSequenceOutlinerNodeHandle> ULevelSequenceEditorSubsystem::GetOutlinerChildren(const FLevelSequenceOutlinerNodeHandle& Node, const FString& TypeFilter) const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	FContext Context;
	if (!GetContext(Context))
	{
		return {};
	}
	// Listing children changes nothing in the outliner, so one tree serves both resolving and converting.
	const FNodeTree Tree = BuildTree(Context);
	TArray<FNode> Nodes;
	if (!ResolveNodes(Context, Tree, { Node }, ENodeCapability::Outliner, Nodes))
	{
		return {};
	}
	TArray<FNode> Children = Context.Outliner->GetChildren(Nodes[0]);
	if (!TypeFilter.IsEmpty())
	{
		Children.RemoveAll([&TypeFilter](const FNode& Child)
		{
			return Child.Type.ToString() != TypeFilter;
		});
	}
	return ConvertNodes(Context, Tree, Children);
}

TArray<UMovieSceneSection*> ULevelSequenceEditorSubsystem::GetSectionsForNodes(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes) const
{
	using namespace UE::Sequencer;
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	FContext Context;
	TArray<FNode> Pending;
	if (!GetContext(Context) || !ResolveNodes(Context, Nodes, ENodeCapability::Outliner, Pending))
	{
		return {};
	}
	TArray<UMovieSceneSection*> Sections;
	TSet<UMovieSceneSection*> SeenSections;
	auto AddSection = [&Sections, &SeenSections](UMovieSceneSection* Section)
	{
		bool bAlreadySeen = false;
		SeenSections.Add(Section, &bAlreadySeen);
		if (!bAlreadySeen)
		{
			Sections.Add(Section);
		}
	};
	while (!Pending.IsEmpty())
	{
		const FNode Node = Pending.Pop(EAllowShrinking::No);
		TViewModelPtr<ITrackAreaExtension> TrackArea = Node.WeakViewModel.ImplicitPin();
		if (TrackArea)
		{
			for (TViewModelPtr<FSectionModel> SectionModel : TrackArea->GetTrackAreaModelListAs<FSectionModel>())
			{
				if (UMovieSceneSection* Section = SectionModel->GetSection())
				{
					AddSection(Section);
				}
			}
			for (TViewModelPtr<FChannelModel> ChannelModel : TrackArea->GetTrackAreaModelListAs<FChannelModel>())
			{
				if (UMovieSceneSection* Section = ChannelModel->GetSection())
				{
					AddSection(Section);
				}
			}
		}
		Pending.Append(Context.Outliner->GetChildren(Node));
	}
	return Sections;
}

TArray<FLevelSequenceOutlinerNodeHandle> ULevelSequenceEditorSubsystem::GetOutlinerSelection() const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	FContext Context;
	if (!GetContext(Context))
	{
		return {};
	}
	return ConvertNodes(Context, Context.Outliner->GetSelection());
}

bool ULevelSequenceEditorSubsystem::SetOutlinerSelection(const TArray<FLevelSequenceOutlinerNodeHandle>& Handles)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	FContext Context;
	if (!GetContext(Context))
	{
		return false;
	}
	TArray<FNode> Nodes;
	if (!ResolveNodes(Context, Handles, ENodeCapability::Selectable, Nodes))
	{
		return false;
	}
	Context.Outliner->SetSelection(Nodes);
	return true;
}

FString ULevelSequenceEditorSubsystem::GetNodeLabel(const FLevelSequenceOutlinerNodeHandle& Handle) const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	FContext Context;
	if (!GetContext(Context))
	{
		return {};
	}
	TArray<FNode> Nodes;
	return ResolveNodes(Context, { Handle }, ENodeCapability::Outliner, Nodes)
		? USequencerViewModelStructExtensions::GetLabel(Nodes[0]) : FString();
}

bool ULevelSequenceEditorSubsystem::SetNodeExpanded(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, bool bExpanded)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	FContext Context;
	if (!GetContext(Context))
	{
		return false;
	}
	const FNodeTree Tree = BuildTree(Context);
	TArray<FNode> Resolved;
	if (!ResolveNodes(Context, Tree, Nodes, ENodeCapability::Outliner, Resolved))
	{
		return false;
	}
	TArray<FString> Paths;
	Paths.Reserve(Nodes.Num());
	for (const FLevelSequenceOutlinerNodeHandle& Node : Nodes)
	{
		Paths.Add(Node.NodePath);
	}
	SetExpansionByPaths(Context, Tree, Paths, bExpanded);
	return true;
}

bool ULevelSequenceEditorSubsystem::IsNodeExpanded(const FLevelSequenceOutlinerNodeHandle& Handle) const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	FContext Context;
	if (!GetContext(Context))
	{
		return false;
	}
	TArray<FNode> Nodes;
	return ResolveNodes(Context, { Handle }, ENodeCapability::Outliner, Nodes) && Context.Outliner->IsExpanded(Nodes[0]);
}

bool ULevelSequenceEditorSubsystem::SetNodeMuted(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, bool bMuted)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	return ApplyState(Nodes, bMuted, ENodeCapability::Mutable, &USequencerOutlinerScriptingObject::SetMuteNodes);
}

bool ULevelSequenceEditorSubsystem::SetNodeSolo(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, bool bSoloed)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	return ApplyState(Nodes, bSoloed, ENodeCapability::Soloable, &USequencerOutlinerScriptingObject::SetSoloNodes);
}

TArray<FLevelSequenceOutlinerNodeHandle> ULevelSequenceEditorSubsystem::GetMutedNodes() const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	return GetState(&USequencerOutlinerScriptingObject::GetMuteNodes);
}

TArray<FLevelSequenceOutlinerNodeHandle> ULevelSequenceEditorSubsystem::GetSoloedNodes() const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	return GetState(&USequencerOutlinerScriptingObject::GetSoloNodes);
}

bool ULevelSequenceEditorSubsystem::SetNodeDeactivated(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, bool bDeactivated)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	return ApplyState(Nodes, bDeactivated, ENodeCapability::Deactivatable, &USequencerOutlinerScriptingObject::SetDeactivatedNodes);
}

TArray<FLevelSequenceOutlinerNodeHandle> ULevelSequenceEditorSubsystem::GetDeactivatedNodes() const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	return GetState(&USequencerOutlinerScriptingObject::GetDeactivatedNodes);
}

bool ULevelSequenceEditorSubsystem::SetNodeLocked(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, bool bLocked)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	return ApplyState(Nodes, bLocked, ENodeCapability::Lockable, &USequencerOutlinerScriptingObject::SetLockedNodes);
}

TArray<FLevelSequenceOutlinerNodeHandle> ULevelSequenceEditorSubsystem::GetLockedNodes() const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	return GetState(&USequencerOutlinerScriptingObject::GetLockedNodes);
}

bool ULevelSequenceEditorSubsystem::SetNodePinned(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, bool bPinned)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	return ApplyState(Nodes, bPinned, ENodeCapability::Pinnable, &USequencerOutlinerScriptingObject::SetPinnedNodes);
}

TArray<FLevelSequenceOutlinerNodeHandle> ULevelSequenceEditorSubsystem::GetPinnedNodes() const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;
	return GetState(&USequencerOutlinerScriptingObject::GetPinnedNodes);
}

bool ULevelSequenceEditorSubsystem::SetNodeHidden(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, const bool bHidden)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	return ApplyHideIsolate(Nodes, [bHidden](FSequencerTrackFilter_HideIsolate& InFilter, const FOutlinerRowSet& InRows)
	{
		if (bHidden)
		{
			InFilter.HideTracks(InRows, true);
		}
		else
		{
			InFilter.UnhideTracks(InRows);
		}
	});
}

TArray<FLevelSequenceOutlinerNodeHandle> ULevelSequenceEditorSubsystem::GetHiddenNodes() const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	FContext Context;
	if (!GetContext(Context))
	{
		return {};
	}

	return GetNodesDirectlySet(Context, &FSequencerTrackFilter_HideIsolate::IsTrackDirectlyHidden);
}

bool ULevelSequenceEditorSubsystem::IsNodeHidden(const FLevelSequenceOutlinerNodeHandle& Handle) const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	FContext Context;
	if (!GetContext(Context))
	{
		return false;
	}

	TArray<FNode> Nodes;
	if (!ResolveNodes(Context, { Handle }, ENodeCapability::Outliner, Nodes))
	{
		return false;
	}

	const FOutlinerRow Row = Nodes[0].WeakViewModel.ImplicitPin();
	return Row.IsValid() && GetHideIsolateFilter(Context)->IsTrackHidden(Row);
}

bool ULevelSequenceEditorSubsystem::SetNodeIsolated(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, const bool bIsolated)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	return ApplyHideIsolate(Nodes, [bIsolated](FSequencerTrackFilter_HideIsolate& InFilter, const FOutlinerRowSet& InRows)
	{
		if (bIsolated)
		{
			InFilter.IsolateTracks(InRows, true);
		}
		else
		{
			InFilter.UnisolateTracks(InRows);
		}
	});
}

TArray<FLevelSequenceOutlinerNodeHandle> ULevelSequenceEditorSubsystem::GetIsolatedNodes() const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	FContext Context;
	if (!GetContext(Context))
	{
		return {};
	}

	return GetNodesDirectlySet(Context, &FSequencerTrackFilter_HideIsolate::IsTrackDirectlyIsolated);
}

bool ULevelSequenceEditorSubsystem::IsNodeIsolated(const FLevelSequenceOutlinerNodeHandle& Handle) const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	FContext Context;
	if (!GetContext(Context))
	{
		return false;
	}

	TArray<FNode> Nodes;
	if (!ResolveNodes(Context, { Handle }, ENodeCapability::Outliner, Nodes))
	{
		return false;
	}

	const FOutlinerRow Row = Nodes[0].WeakViewModel.ImplicitPin();
	return Row.IsValid() && GetHideIsolateFilter(Context)->IsTrackIsolated(Row);
}

bool ULevelSequenceEditorSubsystem::ShowAllNodes()
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	FContext Context;
	if (!GetContext(Context))
	{
		return false;
	}

	GetHideIsolateFilter(Context)->ShowAllTracks();

	return true;
}

TArray<UMovieSceneNodeGroup*> ULevelSequenceEditorSubsystem::GetNodeGroups() const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	FContext Context;
	if (!GetContext(Context))
	{
		return {};
	}

	TArray<UMovieSceneNodeGroup*> Groups;
	for (UMovieSceneNodeGroup* const Group : Context.Sequencer->GetFocusedMovieSceneSequence()->GetMovieScene()->GetNodeGroups())
	{
		Groups.Add(Group);
	}

	return Groups;
}

UMovieSceneNodeGroup* ULevelSequenceEditorSubsystem::CreateNodeGroup(const FName Name, const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	FContext Context;
	FName TrimmedName;
	if (!GetContext(Context, true) || !TrimNodeGroupName(Name, TrimmedName))
	{
		return nullptr;
	}

	TArray<FNode> Resolved;
	if (!ResolveNodes(Context, Nodes, ENodeCapability::Groupable, Resolved))
	{
		return nullptr;
	}

	UMovieSceneNodeGroupCollection& NodeGroups = Context.Sequencer->GetFocusedMovieSceneSequence()->GetMovieScene()->GetNodeGroups();

	const FScopedTransaction Transaction(LOCTEXT("CreateNodeGroup", "Create New Group"));

	UMovieSceneNodeGroup* const Group = NewObject<UMovieSceneNodeGroup>(&NodeGroups, NAME_None, RF_Transactional);
	Group->SetName(TrimmedName);
	for (const FLevelSequenceOutlinerNodeHandle& Node : Nodes)
	{
		Group->AddNode(Node.NodePath);
	}
	NodeGroups.AddNodeGroup(Group);

	return Group;
}

void ULevelSequenceEditorSubsystem::DeleteNodeGroup(UMovieSceneNodeGroup* const Group)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	FContext Context;
	if (!GetContext(Context, true))
	{
		return;
	}

	if (UMovieScene* const MovieScene = GetMovieSceneOfNodeGroup(Context, Group))
	{
		const FScopedTransaction Transaction(LOCTEXT("DeleteNodeGroup", "Delete Group"));

		MovieScene->GetNodeGroups().RemoveNodeGroup(Group);
	}
}

FName ULevelSequenceEditorSubsystem::GetNodeGroupName(UMovieSceneNodeGroup* const Group) const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	FContext Context;
	return GetContext(Context) && GetMovieSceneOfNodeGroup(Context, Group) ? Group->GetName() : NAME_None;
}

void ULevelSequenceEditorSubsystem::SetNodeGroupName(UMovieSceneNodeGroup* const Group, const FName Name)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	FContext Context;
	FName TrimmedName;
	if (!GetContext(Context, true) || !GetMovieSceneOfNodeGroup(Context, Group) || !TrimNodeGroupName(Name, TrimmedName) || Group->GetName() == TrimmedName)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("RenameNodeGroup", "Rename Group"));

	Group->SetName(TrimmedName);
}

TArray<FLevelSequenceOutlinerNodeHandle> ULevelSequenceEditorSubsystem::GetNodeGroupNodes(UMovieSceneNodeGroup* const Group) const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	FContext Context;
	if (!GetContext(Context) || !GetMovieSceneOfNodeGroup(Context, Group))
	{
		return {};
	}

	TArray<FHandle> Handles;

	const FNodeTree Tree = BuildTree(Context);
	for (const FNodeEntry& Entry : Tree.Entries)
	{
		if (Tree.IsAddressable(Entry) && Group->ContainsNode(Entry.Path))
		{
			Handles.Add(MakeHandle(Context, Entry));
		}
	}

	return Handles;
}

TArray<FString> ULevelSequenceEditorSubsystem::GetNodeGroupPaths(UMovieSceneNodeGroup* const Group) const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	FContext Context;
	if (!GetContext(Context) || !GetMovieSceneOfNodeGroup(Context, Group))
	{
		return {};
	}

	const TArrayView<FString> Nodes = Group->GetNodes();
	return TArray<FString>(Nodes.GetData(), Nodes.Num());
}

void ULevelSequenceEditorSubsystem::AddNodesToNodeGroup(UMovieSceneNodeGroup* const Group, const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	EditNodeGroupMembers(Group, Nodes, true);
}

void ULevelSequenceEditorSubsystem::RemoveNodesFromNodeGroup(UMovieSceneNodeGroup* const Group, const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	EditNodeGroupMembers(Group, Nodes, false);
}

void ULevelSequenceEditorSubsystem::RemoveNodePathsFromNodeGroup(UMovieSceneNodeGroup* const Group, const TArray<FString>& Paths)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	FContext Context;
	if (!GetContext(Context, true) || !GetMovieSceneOfNodeGroup(Context, Group))
	{
		return;
	}

	TArray<FString> PathsToRemove;

	for (const FString& Path : Paths)
	{
		if (Group->ContainsNode(Path))
		{
			PathsToRemove.AddUnique(Path);
		}
	}

	if (PathsToRemove.IsEmpty())
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("RemoveNodesFromNodeGroup", "Remove Items From Group"));

	for (const FString& Path : PathsToRemove)
	{
		Group->RemoveNode(Path);
	}
}

void ULevelSequenceEditorSubsystem::SetNodeGroupFilterEnabled(UMovieSceneNodeGroup* const Group, const bool bEnabled)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	FContext Context;
	if (!GetContext(Context) || !GetMovieSceneOfNodeGroup(Context, Group))
	{
		return;
	}

	Group->SetEnableFilter(bEnabled);
}

bool ULevelSequenceEditorSubsystem::IsNodeGroupFilterEnabled(UMovieSceneNodeGroup* const Group) const
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	FContext Context;
	return GetContext(Context)
		&& GetMovieSceneOfNodeGroup(Context, Group)
		&& Group->GetEnableFilter();
}

void ULevelSequenceEditorSubsystem::SortAllNodes()
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	constexpr bool bRequireWritable = true;
	FContext Context;
	if (!GetContext(Context, bRequireWritable))
	{
		return;
	}

	Context.Sequencer->SortAllNodesAndDescendants();
}

void ULevelSequenceEditorSubsystem::SortNodesByStartTime(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes, const bool bDescending)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	constexpr bool bSortByItemOrder = false;
	SortRows(Nodes, bSortByItemOrder, bDescending);
}

void ULevelSequenceEditorSubsystem::ReorderNodes(const TArray<FLevelSequenceOutlinerNodeHandle>& Nodes)
{
	using namespace UE::LevelSequenceEditor::OutlinerTools::Private;

	constexpr bool bSortByItemOrder = true;
	constexpr bool bDescending = false;
	SortRows(Nodes, bSortByItemOrder, bDescending);
}

#undef LOCTEXT_NAMESPACE
