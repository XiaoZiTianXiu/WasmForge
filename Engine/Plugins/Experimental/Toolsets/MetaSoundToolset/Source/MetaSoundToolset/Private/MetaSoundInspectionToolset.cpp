// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaSoundInspectionToolset.h"

#include "Kismet/KismetSystemLibrary.h"
#include "MetaSoundToolsetUtils.h"
#include "MetaSoundToolsetLibrary.h"
#include "MetasoundBuilderBase.h"

namespace UE::MetaSoundToolset::Private
{
	/** Ids of the nodes an interface contributes on a builder, or empty when undeclared. */
	static TArray<FGuid> InterfaceNodeIds(const FString& BuilderName, const FString& InterfaceName, bool bInputs)
	{
		TArray<FGuid> Results;

		UMetaSoundBuilderBase* Builder = FindBuilderOrRaise(BuilderName);
		if (!Builder)
		{
			return Results;
		}

		const FName Interface(*InterfaceName);
		if (!Builder->InterfaceIsDeclared(Interface))
		{
			return Results;
		}

		EMetaSoundBuilderResult Result = EMetaSoundBuilderResult::Failed;
		const TArray<FMetaSoundNodeHandle> Handles = bInputs
			? Builder->FindInterfaceInputNodes(Interface, Result)
			: Builder->FindInterfaceOutputNodes(Interface, Result);

		if (Result != EMetaSoundBuilderResult::Succeeded)
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(
				TEXT("Failed to find interface %s nodes for '%s'."),
				bInputs ? TEXT("input") : TEXT("output"), *InterfaceName));
			return Results;
		}

		Results.Reserve(Handles.Num());
		for (const FMetaSoundNodeHandle& Handle : Handles)
		{
			Results.Add(Library::GetNodeHandleId(Handle));
		}
		return Results;
	}

	/** Resolves a builder and a page together, raising and returning null if either fails. */
	static UMetaSoundBuilderBase* FindBuilderAndPage(const FString& BuilderName, const FString& Page,
		FGuid& OutPageId)
	{
		UMetaSoundBuilderBase* Builder = FindBuilderOrRaise(BuilderName);
		if (!Builder)
		{
			return nullptr;
		}

		FString Error;
		if (!ResolvePageOnAsset(Builder, Page, OutPageId, Error))
		{
			UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: %s"), *BuilderName, *Error));
			return nullptr;
		}
		return Builder;
	}

	/**
	 * Node identity for cross-page matching, by class not id. Duplicating a page preserves ids, but
	 * an independently built page does not, and that is the case a diff answers. Cost: says how many
	 * same-class nodes differ, not which.
	 */
	struct FNodeClassKey
	{
		FMetasoundFrontendClassName ClassName;
		FMetasoundFrontendVersionNumber Version;

		bool operator==(const FNodeClassKey& Other) const
		{
			return ClassName == Other.ClassName
				&& Version.Major == Other.Version.Major
				&& Version.Minor == Other.Version.Minor;
		}
	};

	/** An edge's identity, by the classes it joins rather than the node ids. */
	struct FEdgeClassKey
	{
		FMetasoundFrontendClassName FromClass;
		FName FromPin;
		FMetasoundFrontendClassName ToClass;
		FName ToPin;

		bool operator==(const FEdgeClassKey& Other) const
		{
			return FromClass == Other.FromClass && FromPin == Other.FromPin
				&& ToClass == Other.ToClass && ToPin == Other.ToPin;
		}
	};

	/**
	 * Splits two keyed lists into the entries unmatched on each side, counts significant. Not a set
	 * difference: each match consumes one entry from the other side, so four against ten reports six.
	 */
	template <typename ItemType, typename KeyType>
	static void MultisetDiff(const TArray<ItemType>& AItems, const TArray<KeyType>& AKeys,
		const TArray<ItemType>& BItems, const TArray<KeyType>& BKeys,
		TArray<ItemType>& OutOnlyInA, TArray<ItemType>& OutOnlyInB)
	{
		TArray<int32> BRemaining;
		BRemaining.Reserve(BItems.Num());
		for (int32 Index = 0; Index < BItems.Num(); ++Index)
		{
			BRemaining.Add(Index);
		}

		for (int32 AIndex = 0; AIndex < AItems.Num(); ++AIndex)
		{
			int32 MatchPosition = INDEX_NONE;
			for (int32 Position = 0; Position < BRemaining.Num(); ++Position)
			{
				if (BKeys[BRemaining[Position]] == AKeys[AIndex])
				{
					MatchPosition = Position;
					break;
				}
			}

			if (MatchPosition == INDEX_NONE)
			{
				OutOnlyInA.Add(AItems[AIndex]);
			}
			else
			{
				BRemaining.RemoveAt(MatchPosition);
			}
		}

		for (const int32 Index : BRemaining)
		{
			OutOnlyInB.Add(BItems[Index]);
		}
	}

	static FNodeClassKey ClassKeyOf(const FMetaSoundToolsetNode& Node)
	{
		return FNodeClassKey{ Node.ClassName, Node.Version };
	}

	/** The class an edge endpoint refers to, or an empty name when the token names no indexed node. */
	static FMetasoundFrontendClassName ClassForToken(
		const TMap<FGuid, FMetasoundFrontendClassName>& ClassById, const FString& Token)
	{
		FGuid Id;
		if (FGuid::Parse(Token, Id))
		{
			if (const FMetasoundFrontendClassName* Found = ClassById.Find(Id))
			{
				return *Found;
			}
		}
		return FMetasoundFrontendClassName();
	}

	/** Edge keys need the node listing to turn an endpoint id into the class it refers to. */
	static TArray<FEdgeClassKey> EdgeKeys(const TArray<FMetaSoundToolsetConnection>& Edges,
		const TArray<FMetaSoundToolsetNode>& Nodes)
	{
		TMap<FGuid, FMetasoundFrontendClassName> ClassById;
		for (const FMetaSoundToolsetNode& Node : Nodes)
		{
			ClassById.Add(Node.NodeId, Node.ClassName);
		}

		TArray<FEdgeClassKey> Keys;
		Keys.Reserve(Edges.Num());
		for (const FMetaSoundToolsetConnection& Edge : Edges)
		{
			Keys.Add(FEdgeClassKey{
				ClassForToken(ClassById, Edge.FromNode), Edge.FromPin,
				ClassForToken(ClassById, Edge.ToNode), Edge.ToPin });
		}
		return Keys;
	}
}

bool UMetaSoundInspectionToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	// A preset's whole editable surface, its graph inputs and their defaults, already comes back from
	// creating or attaching its builder.
	return Super::IsToolsetHidden_Implementation(Provider) || UE::MetaSoundToolset::IsRestrictedMode();
}

UE::MetaSoundToolset::FMetaSoundToolsetDocumentDetails UMetaSoundInspectionToolset::DescribeGraph(
	const FString& BuilderName, const FString& Page)
{
	using namespace UE::MetaSoundToolset;

	FGuid PageId;
	UMetaSoundBuilderBase* Builder = Private::FindBuilderAndPage(BuilderName, Page, PageId);
	if (!Builder)
	{
		return FMetaSoundToolsetDocumentDetails();
	}
	return BuildGraphDetails(Builder, FName(*BuilderName), PageId);
}

TArray<UE::MetaSoundToolset::FMetaSoundToolsetNode> UMetaSoundInspectionToolset::FindAllNodes(
	const FString& BuilderName, const FString& Page)
{
	using namespace UE::MetaSoundToolset;

	FGuid PageId;
	UMetaSoundBuilderBase* Builder = Private::FindBuilderAndPage(BuilderName, Page, PageId);
	if (!Builder)
	{
		return TArray<FMetaSoundToolsetNode>();
	}

	return FNodeIndex(Builder, PageId).GetNodes();
}

TArray<UE::MetaSoundToolset::FMetaSoundToolsetConnection> UMetaSoundInspectionToolset::FindAllConnections(
	const FString& BuilderName, const FString& Page)
{
	using namespace UE::MetaSoundToolset;

	FGuid PageId;
	UMetaSoundBuilderBase* Builder = Private::FindBuilderAndPage(BuilderName, Page, PageId);
	if (!Builder)
	{
		return TArray<FMetaSoundToolsetConnection>();
	}
	// Via the graph record, which already maps edge endpoints from ids onto refs.
	return BuildGraphRecord(Builder, FName(*BuilderName), PageId).Connections;
}

UE::MetaSoundToolset::FMetaSoundToolsetNodeInstance UMetaSoundInspectionToolset::DescribeNode(
	const FString& BuilderName, const FString& Node, const FString& Page)
{
	using namespace UE::MetaSoundToolset;

	FGuid PageId;
	UMetaSoundBuilderBase* Builder = Private::FindBuilderAndPage(BuilderName, Page, PageId);
	if (!Builder)
	{
		return FMetaSoundToolsetNodeInstance();
	}

	const FNodeIndex Index(Builder, PageId);
	FGuid NodeId;
	FString Error;
	if (!Index.Resolve(Node, NodeId, Error))
	{
		UKismetSystemLibrary::RaiseScriptError(Error);
		return FMetaSoundToolsetNodeInstance();
	}

	// Identity off the index, so this reports the same record a document read does.
	const FMetaSoundToolsetNode* Listed = Index.FindNode(NodeId);
	if (!Listed)
	{
		// Resolve answers graph-member names against the build page, so a member name plus a Page
		// naming an independently built page lands here with an id that page does not carry.
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(
			TEXT("'%s' resolved to node %s, which is not on the page read. Graph input and output "
				"names resolve against the page mutations target, so pass that page, or address the "
				"node by a ref FindAllNodes reported for this one."),
			*Node, *NodeId.ToString(EGuidFormats::DigitsWithHyphens)));
		return FMetaSoundToolsetNodeInstance();
	}
	return Library::GetNodeInstance(Builder, *Listed, PageId);
}

TArray<UE::MetaSoundToolset::FMetaSoundToolsetGraphMember> UMetaSoundInspectionToolset::FindGraphInputs(
	const FString& BuilderName, const FString& Page)
{
	using namespace UE::MetaSoundToolset;

	FGuid PageId;
	UMetaSoundBuilderBase* Builder = Private::FindBuilderAndPage(BuilderName, Page, PageId);
	if (!Builder)
	{
		return TArray<FMetaSoundToolsetGraphMember>();
	}
	// Via the graph record so inputs carry the defaults stored on that page.
	return BuildGraphRecord(Builder, FName(*BuilderName), PageId).Inputs;
}

TArray<UE::MetaSoundToolset::FMetaSoundToolsetGraphMember> UMetaSoundInspectionToolset::FindGraphOutputs(
	const FString& BuilderName)
{
	using namespace UE::MetaSoundToolset;

	UMetaSoundBuilderBase* Builder = FindBuilderOrRaise(BuilderName);
	if (!Builder)
	{
		return TArray<FMetaSoundToolsetGraphMember>();
	}
	return Library::GetGraphOutputs(Builder);
}

TArray<UE::MetaSoundToolset::FMetaSoundToolsetGraphMember> UMetaSoundInspectionToolset::FindGraphVariables(
	const FString& BuilderName, const FString& Page)
{
	using namespace UE::MetaSoundToolset;

	FGuid PageId;
	UMetaSoundBuilderBase* Builder = Private::FindBuilderAndPage(BuilderName, Page, PageId);
	if (!Builder)
	{
		return TArray<FMetaSoundToolsetGraphMember>();
	}
	return Library::GetGraphVariables(Builder, PageId);
}

TArray<FMetasoundFrontendVersion> UMetaSoundInspectionToolset::FindBuilderInterfaces(
	const FString& BuilderName)
{
	using namespace UE::MetaSoundToolset;

	UMetaSoundBuilderBase* Builder = FindBuilderOrRaise(BuilderName);
	if (!Builder)
	{
		return TArray<FMetasoundFrontendVersion>();
	}
	return Library::GetBuilderInterfaces(Builder);
}

TArray<FGuid> UMetaSoundInspectionToolset::FindInterfaceInputNodes(const FString& BuilderName,
	const FString& InterfaceName)
{
	return UE::MetaSoundToolset::Private::InterfaceNodeIds(BuilderName, InterfaceName, /*bInputs*/ true);
}

TArray<FGuid> UMetaSoundInspectionToolset::FindInterfaceOutputNodes(const FString& BuilderName,
	const FString& InterfaceName)
{
	return UE::MetaSoundToolset::Private::InterfaceNodeIds(BuilderName, InterfaceName, /*bInputs*/ false);
}

// ---------------------------------------------------------------------------
// Pages
// ---------------------------------------------------------------------------

TArray<UE::MetaSoundToolset::FMetaSoundToolsetPageInfo> UMetaSoundInspectionToolset::FindGraphPages(
	const FString& BuilderName)
{
	using namespace UE::MetaSoundToolset;

	UMetaSoundBuilderBase* Builder = FindBuilderOrRaise(BuilderName);
	if (!Builder)
	{
		return TArray<FMetaSoundToolsetPageInfo>();
	}
	return Library::GetGraphPages(Builder);
}

TArray<UE::MetaSoundToolset::FMetaSoundToolsetDefaultInfo> UMetaSoundInspectionToolset::FindGraphInputDefaults(
	const FString& BuilderName, const FString& Page)
{
	using namespace UE::MetaSoundToolset;

	FGuid PageId;
	UMetaSoundBuilderBase* Builder = Private::FindBuilderAndPage(BuilderName, Page, PageId);
	if (!Builder)
	{
		return TArray<FMetaSoundToolsetDefaultInfo>();
	}
	return Library::GetGraphInputDefaults(Builder, PageId);
}

UE::MetaSoundToolset::FMetaSoundToolsetPageDiff UMetaSoundInspectionToolset::DiffPages(
	const FString& BuilderName, const FString& PageA, const FString& PageB)
{
	using namespace UE::MetaSoundToolset;

	FMetaSoundToolsetPageDiff Diff;

	FGuid PageAId;
	UMetaSoundBuilderBase* Builder = Private::FindBuilderAndPage(BuilderName, PageA, PageAId);
	if (!Builder)
	{
		return Diff;
	}

	FGuid PageBId;
	FString Error;
	if (!ResolvePageOnAsset(Builder, PageB, PageBId, Error))
	{
		UKismetSystemLibrary::RaiseScriptError(FString::Printf(TEXT("%s: %s"), *BuilderName, *Error));
		return Diff;
	}

	Diff.PageA = Library::GetPageName(PageAId);
	Diff.PageB = Library::GetPageName(PageBId);

	// Read by id. Switching to read each page and restoring afterwards left the builder on the wrong
	// page whenever the restore failed.
	const TArray<FMetaSoundToolsetNode> ANodes = Library::GetAllNodes(Builder, PageAId);
	const TArray<FMetaSoundToolsetNode> BNodes = Library::GetAllNodes(Builder, PageBId);
	const TArray<FMetaSoundToolsetConnection> AEdges = Library::GetAllEdges(Builder, PageAId);
	const TArray<FMetaSoundToolsetConnection> BEdges = Library::GetAllEdges(Builder, PageBId);

	TArray<Private::FNodeClassKey> AKeys, BKeys;
	for (const FMetaSoundToolsetNode& Node : ANodes)
	{
		AKeys.Add(Private::ClassKeyOf(Node));
	}
	for (const FMetaSoundToolsetNode& Node : BNodes)
	{
		BKeys.Add(Private::ClassKeyOf(Node));
	}
	Private::MultisetDiff(ANodes, AKeys, BNodes, BKeys, Diff.NodesOnlyOnPageA, Diff.NodesOnlyOnPageB);

	Private::MultisetDiff(AEdges, Private::EdgeKeys(AEdges, ANodes), BEdges,
		Private::EdgeKeys(BEdges, BNodes), Diff.EdgesOnlyOnPageA, Diff.EdgesOnlyOnPageB);

	const TArray<FMetaSoundToolsetDefaultInfo> ADefaults = Library::GetGraphInputDefaults(Builder, PageAId);
	const TArray<FMetaSoundToolsetDefaultInfo> BDefaults = Library::GetGraphInputDefaults(Builder, PageBId);

	TMap<FName, FMetaSoundToolsetDefaultInfo> AByName;
	for (const FMetaSoundToolsetDefaultInfo& Entry : ADefaults)
	{
		AByName.Add(Entry.Pin, Entry);
	}
	TMap<FName, FMetaSoundToolsetDefaultInfo> BByName;
	for (const FMetaSoundToolsetDefaultInfo& Entry : BDefaults)
	{
		BByName.Add(Entry.Pin, Entry);
	}

	for (const TPair<FName, FMetaSoundToolsetDefaultInfo>& Entry : AByName)
	{
		const FMetaSoundToolsetDefaultInfo* OnB = BByName.Find(Entry.Key);
		if (!OnB)
		{
			Diff.InputDefaultsOnlyOnPageA.Add(Entry.Value);
			continue;
		}

		// Compared on the rendered value; ValueType keeps None apart from a genuinely empty string.
		if (Entry.Value.Value != OnB->Value || Entry.Value.ValueType != OnB->ValueType)
		{
			FMetaSoundToolsetGraphInputPageDefaultPair Pair;
			Pair.InputName = Entry.Key;
			Pair.DefaultOnPageA = Entry.Value;
			Pair.DefaultOnPageB = *OnB;
			Diff.InputDefaultsDiffering.Add(MoveTemp(Pair));
		}
	}

	for (const TPair<FName, FMetaSoundToolsetDefaultInfo>& Entry : BByName)
	{
		if (!AByName.Contains(Entry.Key))
		{
			Diff.InputDefaultsOnlyOnPageB.Add(Entry.Value);
		}
	}

	return Diff;
}
