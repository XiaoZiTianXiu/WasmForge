// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslToolset.h"

#include "BlueprintDslDomain.h"
#include "BlueprintDslDomainInternal.h"
#include "BlueprintDslOps.h"
#include "Algo/StableSort.h"
#include "BlueprintEditorLibrary/BlueprintReferences.h"
#include "Containers/Set.h"
#include "Dom/JsonObject.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/DslTextEdits.h"
#include "GraphDsl/GraphDslAssetGuard.h"
#include "GraphDsl/GraphDslDocs.h"
#include "GraphDsl/GraphDslService.h"
#include "K2Node_CallFunction.h"
#include "K2Node_Composite.h"
#include "K2Node_MacroInstance.h"
#include "Kismet/KismetStringLibrary.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Templates/TypeHash.h"
#include "ToolsetRegistry/AssetHelpers.h"

namespace
{
	// Converts the reflected tool input to the core edit type.
	TArray<UE::GraphDsl::FDslTextEdit> ToCoreEdits(const TArray<FGraphDslTextReplacement>& BoundaryEdits)
	{
		TArray<UE::GraphDsl::FDslTextEdit> Out;
		Out.Reserve(BoundaryEdits.Num());
		for (const FGraphDslTextReplacement& E : BoundaryEdits)
		{
			UE::GraphDsl::FDslTextEdit CoreEdit;
			CoreEdit.OldString  = E.OldString;
			CoreEdit.NewString  = E.NewString;
			CoreEdit.bReplaceAll = E.bReplaceAll;
			Out.Add(MoveTemp(CoreEdit));
		}
		return Out;
	}

	// Omits a canonical payload the caller can already reproduce byte-for-byte.
	FGraphDslWriteResult ToWriteResult(UE::GraphDsl::FGraphDslResult&& CoreResult)
	{
		FGraphDslWriteResult Out;
		Out.bDslOmitted = CoreResult.bDslMatchesInput;
		if (!Out.bDslOmitted)
		{
			Out.Dsl = MoveTemp(CoreResult.Dsl);
		}
		Out.Revision = MoveTemp(CoreResult.Revision);
		Out.Warnings = MoveTemp(CoreResult.Warnings);
		Out.EntryFallbacks = CoreResult.EntryFallbacks;
		return Out;
	}

	UE::GraphDsl::BlueprintDsl::FBlueprintDslDomain& BlueprintDomain()
	{
		return UE::GraphDsl::BlueprintDsl::FBlueprintDslDomain::Get();
	}

	// Loads the Blueprint at AssetPath for Diff and FindNodeReferences, raising a script error on failure.
	UBlueprint* LoadBlueprintForDiff(const FString& AssetPath)
	{
		if (const TOptional<UE::GraphDsl::FGraphDslError> Refusal = UE::GraphDsl::CheckAssetLoadOpensNoPackage(AssetPath))
		{
			UKismetSystemLibrary::RaiseScriptError(Refusal->FormatForModel());
			return nullptr;
		}
		UObject* Asset = UE::ToolsetRegistry::LoadAssetForDiff(AssetPath, /*ExpectedClass*/ nullptr);
		if (Asset && Asset->IsA<UWorld>())
		{
			// A map path is refused with the path of its Level Blueprint.
			UE::GraphDsl::FGraphDslError Error;
			UE::GraphDsl::BlueprintDsl::RequireBlueprint(Asset, Error);
			UKismetSystemLibrary::RaiseScriptError(Error.FormatForModel());
			return nullptr;
		}
		// Raises the type error for any other asset that is not a Blueprint.
		return Asset ? Cast<UBlueprint>(UE::ToolsetRegistry::LoadAssetForDiff(AssetPath, UBlueprint::StaticClass())) : nullptr;
	}
}  // namespace

FGraphDslReadResult UBlueprintDslToolset::Read(const FString& AssetPath, const FString& Scope, bool bIncludePositions)
{
	using namespace UE::GraphDsl;

	TValueOrError<FGraphDslResult, FGraphDslError> Result =
		FGraphDslService::Get().Read(BlueprintDomain(), AssetPath, Scope, bIncludePositions);

	if (Result.HasError())
	{
		UKismetSystemLibrary::RaiseScriptError(Result.GetError().FormatForModel());
		return FGraphDslReadResult();
	}

	FGraphDslResult CoreResult = Result.StealValue();
	FGraphDslReadResult Out;
	Out.Dsl      = MoveTemp(CoreResult.Dsl);
	Out.Revision = MoveTemp(CoreResult.Revision);
	return Out;
}

FGraphDslWriteResult UBlueprintDslToolset::Write(const FString& AssetPath, const FString& Dsl, const FString& Scope)
{
	using namespace UE::GraphDsl;

	TValueOrError<FGraphDslResult, FGraphDslError> Result =
		FGraphDslService::Get().Write(BlueprintDomain(), AssetPath, Dsl, Scope);

	if (Result.HasError())
	{
		UKismetSystemLibrary::RaiseScriptError(Result.GetError().FormatForModel());
		return FGraphDslWriteResult();
	}

	return ToWriteResult(Result.StealValue());
}

FGraphDslWriteResult UBlueprintDslToolset::Edit(
	const FString& AssetPath,
	const TArray<FGraphDslTextReplacement>& Edits,
	const FString& Revision,
	const FString& Scope)
{
	TArray<UE::GraphDsl::FDslTextEdit> CoreEdits = ToCoreEdits(Edits);

	TValueOrError<UE::GraphDsl::FGraphDslResult, UE::GraphDsl::FGraphDslError> Result =
		UE::GraphDsl::FGraphDslService::Get().Edit(BlueprintDomain(), AssetPath, CoreEdits, Revision, Scope);

	if (Result.HasError())
	{
		UKismetSystemLibrary::RaiseScriptError(Result.GetError().FormatForModel());
		return FGraphDslWriteResult();
	}

	return ToWriteResult(Result.StealValue());
}

FString UBlueprintDslToolset::Docs()
{
	using namespace UE::GraphDsl;

	return GetCommonGrammarDocs() + TEXT("\n") + DialectDocsFor(BlueprintDomain());
}

FString UBlueprintDslToolset::Schema(const FString& AssetPath, const FString& NodeType)
{
	using namespace UE::GraphDsl;

	TValueOrError<FString, FGraphDslError> Result =
		FGraphDslService::Get().NodeSchema(BlueprintDomain(), AssetPath, NodeType);
	if (Result.HasError())
	{
		UKismetSystemLibrary::RaiseScriptError(Result.GetError().FormatForModel());
		return FString();
	}
	return Result.StealValue();
}

namespace
{
	/**
	 * Reads one graph's DSL without leaving the asset's sessions changed: the session the read would
	 * replace is put back, or removed when the caller held none.
	 */
	bool ReadGraphText(UBlueprint* Blueprint, const FString& GraphName, FString& OutText)
	{
		using namespace UE::GraphDsl;

		FGraphDslService& Service = FGraphDslService::Get();
		FGraphDslSessionManager& Sessions = Service.GetSessionManager();
		const FString Scope = Names::CanonicalScope(Names::EncodeScopeSegment(GraphName));
		const FString SessionPath = Blueprint->GetPathName();
		const FName DomainName = BlueprintDomain().GetInfo().DomainName;
		const FGraphDslSession* Existing = Sessions.Find(SessionPath, Scope, DomainName);
		const TOptional<FGraphDslSession> Saved = Existing ? TOptional<FGraphDslSession>(*Existing) : TOptional<FGraphDslSession>();

		TValueOrError<FGraphDslResult, FGraphDslError> Result =
			Service.Read(BlueprintDomain(), SessionPath, Scope, /*bIncludePositions*/ false);
		if (Saved.IsSet())
		{
			Sessions.Record(*Saved);
		}
		else
		{
			Sessions.Remove(SessionPath, Scope, DomainName);
		}
		if (Result.HasError())
		{
			UKismetSystemLibrary::RaiseScriptError(Result.GetError().FormatForModel());
			return false;
		}
		OutText = MoveTemp(Result.GetValue().Dsl);
		return true;
	}

	// Class defaults as the actor state when the CDO is an actor, otherwise the CDO's class and properties.
	TSharedPtr<FJsonValue> CanonicalDefaults(UBlueprint* Blueprint)
	{
		UObject* Defaults = Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetDefaultObject() : nullptr;
		if (AActor* DefaultActor = Cast<AActor>(Defaults))
		{
			return MakeShared<FJsonValueObject>(UE::ToolsetRegistry::CanonicalActorStateJson(DefaultActor));
		}

		const TSharedRef<FJsonObject> Result = MakeShared<FJsonObject>();
		if (Defaults)
		{
			// Each Blueprint generates its own class, so its parent stands for it, as for an actor.
			const UClass* ParentClass = Blueprint->ParentClass ? Blueprint->ParentClass.Get() : Defaults->GetClass();
			Result->SetStringField(TEXT("class"), ParentClass->GetPathName());
			Result->SetObjectField(TEXT("properties"), UE::ToolsetRegistry::CanonicalProperties(Defaults));
		}
		return MakeShared<FJsonValueObject>(Result);
	}

	// The graphs Diff compares as DSL. Macro graphs read as DSL entries too, but Diff compares them node by node
	// in their own sections, which also show what their DSL does not, such as a comment bubble.
	TArray<FString> GraphNames(UBlueprint* Blueprint)
	{
		TArray<FString> Names;
		for (const UE::GraphDsl::BlueprintDsl::FBlueprintDslGraphInfo& Info : UE::GraphDsl::BlueprintDsl::NativeOps().GetGraphInfos(Blueprint))
		{
			if (!Info.bMacroGraph)
			{
				Names.Add(Info.Name);
			}
		}
		return Names;
	}

	// The text's lines as DiffString numbers them: a final newline ends the last line rather than starting
	// one, and an empty text, a graph or macro on one side only, has no lines.
	TArray<FString> DiffLines(const FString& Text)
	{
		TArray<FString> Lines;
		if (Text.IsEmpty())
		{
			return Lines;
		}
		Text.ParseIntoArray(Lines, TEXT("\n"), /*InCullEmpty*/ false);
		if (!Lines.IsEmpty() && Lines.Last().IsEmpty() && Text.EndsWith(TEXT("\n")))
		{
			Lines.Pop();
		}
		return Lines;
	}

	// The 0-based index of the line number DiffString prints at Start in a header row, or INDEX_NONE.
	int32 ParseDiffLineNumber(const FString& Row, int32 Start)
	{
		int32 Index = Start;
		while (Index < Row.Len() && Row[Index] == TEXT(' '))
		{
			++Index;
		}
		int32 Number = 0;
		int32 NumDigits = 0;
		while (Index < Row.Len() && FChar::IsDigit(Row[Index]))
		{
			Number = Number * 10 + (Row[Index] - TEXT('0'));
			++Index;
			++NumDigits;
		}
		return NumDigits > 0 ? Number - 1 : INDEX_NONE;
	}

	bool DiffersOnlyInWhitespaceOrCase(const FString& Old, const FString& New)
	{
		auto Collapsed = [](const FString& Line)
		{
			TArray<FString> Words;
			Line.ParseIntoArrayWS(Words);
			return FString::Join(Words, TEXT(" "));
		};
		return Collapsed(Old).Equals(Collapsed(New), ESearchCase::IgnoreCase);
	}

	/**
	 * DiffString, except that a line pair differing only in whitespace or letter case prints exactly,
	 * between bars with tabs as \t. DiffString compares tokens trimmed and ignoring case, so it
	 * renders such a pair with the old line padded to the new one, or reports it unchanged.
	 */
	FString DiffText(const FString& OldText, const FString& NewText)
	{
		if (OldText.Equals(NewText, ESearchCase::CaseSensitive))
		{
			return FString();
		}
		const TArray<FString> OldLines = DiffLines(OldText);
		const TArray<FString> NewLines = DiffLines(NewText);
		auto Fenced = [](const TArray<FString>& Lines, int32 Index)
		{
			return Lines.IsValidIndex(Index) ? FString::Printf(TEXT("|%s|"), *Lines[Index].Replace(TEXT("\t"), TEXT("\\t"))) : FString(TEXT("(no line)"));
		};
		auto ExactPair = [&OldLines, &NewLines, &Fenced](int32 OldIndex, int32 NewIndex)
		{
			return FString::Printf(TEXT("~ [ %04d | %04d ] whitespace or case only\n  old %s\n  new %s\n"),
				OldIndex + 1, NewIndex + 1, *Fenced(OldLines, OldIndex), *Fenced(NewLines, NewIndex));
		};

		TArray<FString> Rows;
		UKismetStringLibrary::DiffString(OldText, NewText).ParseIntoArray(Rows, TEXT("\n"), /*InCullEmpty*/ false);
		TSet<int32> RemovedLines;
		TSet<int32> AddedLines;
		TMap<int32, int32> ChangedLines;
		FString Result;
		for (int32 RowIndex = 0; RowIndex < Rows.Num(); ++RowIndex)
		{
			const FString& Row = Rows[RowIndex];
			if (Row.StartsWith(TEXT("- [")))
			{
				RemovedLines.Add(ParseDiffLineNumber(Row, 3));
			}
			else if (Row.StartsWith(TEXT("+ [")))
			{
				int32 Bar = INDEX_NONE;
				Row.FindChar(TEXT('|'), Bar);
				AddedLines.Add(ParseDiffLineNumber(Row, Bar + 1));
			}
			else if (Row.StartsWith(TEXT("~ [")))
			{
				int32 Bar = INDEX_NONE;
				Row.FindChar(TEXT('|'), Bar);
				const int32 OldIndex = ParseDiffLineNumber(Row, 3);
				const int32 NewIndex = ParseDiffLineNumber(Row, Bar + 1);
				ChangedLines.Add(OldIndex, NewIndex);
				if (OldLines.IsValidIndex(OldIndex) && NewLines.IsValidIndex(NewIndex)
					&& DiffersOnlyInWhitespaceOrCase(OldLines[OldIndex], NewLines[NewIndex]))
				{
					// Its three rendered rows would show the old line padded to the new one.
					Result += ExactPair(OldIndex, NewIndex);
					RowIndex += 3;
					continue;
				}
			}
			if (!Row.IsEmpty())
			{
				Result += Row + TEXT("\n");
			}
		}

		// Lines DiffString neither added, removed nor changed pair up in order.
		int32 OldIndex = 0;
		int32 NewIndex = 0;
		while (OldIndex < OldLines.Num() || NewIndex < NewLines.Num())
		{
			if (RemovedLines.Contains(OldIndex))
			{
				++OldIndex;
			}
			else if (AddedLines.Contains(NewIndex))
			{
				++NewIndex;
			}
			else
			{
				const bool bPaired = OldLines.IsValidIndex(OldIndex) && NewLines.IsValidIndex(NewIndex);
				if (!ChangedLines.Contains(OldIndex)
					&& (!bPaired || !OldLines[OldIndex].Equals(NewLines[NewIndex], ESearchCase::CaseSensitive)))
				{
					Result += ExactPair(OldIndex, NewIndex);
				}
				++OldIndex;
				++NewIndex;
			}
		}
		return Result;
	}

	/** A macro graph node's line in parts, since its output links can only be written once NameMacroNodes has named every node. */
	struct FMacroNodeText
	{
		const UEdGraphNode* Node = nullptr;
		FString Title;
		/** What follows the node's name, before its pins. */
		FString Details;
		TArray<TPair<const UEdGraphPin*, FString>> PinTexts;
		TArray<FString> SubGraphLines;
		/** Tells same-titled nodes apart by their own text and, failing that, by what they link to. */
		uint32 Label = 0;
		FString Name;
	};

	const TCHAR* EnabledStateText(ENodeEnabledState State)
	{
		switch (State)
		{
		case ENodeEnabledState::Disabled:
			return TEXT(" disabled");
		case ENodeEnabledState::DevelopmentOnly:
			return TEXT(" development-only");
		default:
			return TEXT("");
		}
	}

	bool LessCaseSensitive(const FString& A, const FString& B)
	{
		return A.Compare(B, ESearchCase::CaseSensitive) < 0;
	}

	void AppendMacroGraphLines(const UEdGraph& Graph, TSet<const UEdGraph*>& VisitedGraphs, TArray<FString>& OutLines);

	/** A pin's direction, name and type. A tunnel's or macro instance's pin can change direction alone. */
	FString PinSignatureText(const UEdGraphPin& Pin)
	{
		return FString::Printf(TEXT("%s %s %s"), Pin.Direction == EGPD_Input ? TEXT("in") : TEXT("out"),
			*Pin.PinName.ToString(), *UE::BlueprintReferences::PinTypeToText(Pin.PinType));
	}

	FMacroNodeText MakeMacroNodeText(const UEdGraphNode& Node, TSet<const UEdGraph*>& VisitedGraphs)
	{
		FMacroNodeText Text;
		Text.Node = &Node;
		Text.Title = Node.GetNodeTitle(ENodeTitleType::ListView).ToString();
		// An own macro is diffed under its name, so only another asset's macro needs its path.
		if (const UK2Node_MacroInstance* Instance = Cast<UK2Node_MacroInstance>(&Node))
		{
			const UEdGraph* MacroGraph = Instance->GetMacroGraph();
			if (MacroGraph && MacroGraph->GetTypedOuter<UBlueprint>() != Node.GetTypedOuter<UBlueprint>())
			{
				Text.Details += TEXT(" macro ") + MacroGraph->GetPathName();
			}
		}
		Text.Details += EnabledStateText(Node.GetDesiredEnabledState());
		if (!Node.NodeComment.IsEmpty())
		{
			Text.Details += FString::Printf(TEXT(" comment \"%s\""), *Node.NodeComment.ReplaceCharWithEscapedChar());
		}
		if (Node.bCommentBubbleVisible)
		{
			Text.Details += TEXT(" bubble-visible");
		}
		if (Node.bCommentBubblePinned)
		{
			Text.Details += TEXT(" bubble-pinned");
		}
		for (const UEdGraphPin* Pin : Node.Pins)
		{
			if (!Pin)
			{
				continue;
			}
			FString PinText = TEXT(" (") + PinSignatureText(*Pin);
			const FString Default = Pin->LinkedTo.IsEmpty() ? Pin->GetDefaultAsString() : FString();
			if (!Default.IsEmpty())
			{
				PinText += TEXT(" = ") + Default.ReplaceCharWithEscapedChar();
			}
			Text.PinTexts.Emplace(Pin, MoveTemp(PinText));
		}
		for (const UEdGraph* SubGraph : Node.GetSubGraphs())
		{
			if (SubGraph)
			{
				AppendMacroGraphLines(*SubGraph, VisitedGraphs, Text.SubGraphLines);
			}
		}
		Text.SubGraphLines.Sort(&LessCaseSensitive);
		return Text;
	}

	/**
	 * Whether the order of Pin's links changes what the graph does. A call runs once per link of its target
	 * pin, in link order. Any other input holds one link, and an output's links run the same in any order.
	 */
	bool HasOrderedLinks(const UEdGraphPin& Pin)
	{
		const UEdGraphNode* Node = Pin.GetOwningNodeUnchecked();
		return Pin.Direction == EGPD_Input && Node && Node->IsA<UK2Node_CallFunction>() && GetDefault<UEdGraphSchema_K2>()->IsSelfPin(Pin);
	}

	/** The place of the link between Pin and Linked among the links of the end that orders them, or INDEX_NONE. */
	int32 OrderedLinkIndex(const UEdGraphPin& Pin, const UEdGraphPin& Linked)
	{
		if (HasOrderedLinks(Pin))
		{
			return Pin.LinkedTo.IndexOfByKey(&Linked);
		}
		return HasOrderedLinks(Linked) ? Linked.LinkedTo.IndexOfByKey(&Pin) : INDEX_NONE;
	}

	/** The node's own text: everything on its line and under it except its links. */
	FString OwnText(const FMacroNodeText& Text)
	{
		FString Own = Text.Title + Text.Details;
		for (const TPair<const UEdGraphPin*, FString>& PinText : Text.PinTexts)
		{
			Own += PinText.Value;
		}
		return Own + TEXT("\n") + FString::Join(Text.SubGraphLines, TEXT("\n"));
	}

	/**
	 * Names each node by its title, numbered when several nodes share it. Same-titled nodes are
	 * numbered in the order of their own text, ties broken by what they link to and where an ordered
	 * link sits, so the names do not depend on the order the nodes and links were made in.
	 */
	void NameMacroNodes(TArray<FMacroNodeText>& Texts)
	{
		TArray<FString> OwnTexts;
		TMap<const UEdGraphNode*, int32> IndexOfNode;
		for (int32 Index = 0; Index < Texts.Num(); ++Index)
		{
			OwnTexts.Add(OwnText(Texts[Index]));
			Texts[Index].Label = GetTypeHash(OwnTexts.Last());
			IndexOfNode.Add(Texts[Index].Node, Index);
		}
		auto CountLabels = [&Texts]()
		{
			TSet<uint32> Labels;
			for (const FMacroNodeText& Text : Texts)
			{
				Labels.Add(Text.Label);
			}
			return Labels.Num();
		};
		// Each round folds in the labels of the nodes linked to, until a round tells no more nodes apart.
		for (int32 NumLabels = CountLabels(), Round = 0; Round < Texts.Num(); ++Round)
		{
			TArray<uint32> Labels;
			Labels.Reserve(Texts.Num());
			for (const FMacroNodeText& Text : Texts)
			{
				TArray<uint32> LinkHashes;
				for (const TPair<const UEdGraphPin*, FString>& PinText : Text.PinTexts)
				{
					for (const UEdGraphPin* Linked : PinText.Key->LinkedTo)
					{
						if (const int32* LinkedIndex = Linked ? IndexOfNode.Find(Linked->GetOwningNodeUnchecked()) : nullptr)
						{
							const uint32 PinsHash = HashCombineFast(HashCombineFast(GetTypeHash(PinText.Key->PinName.ToString()),
								GetTypeHash(Linked->PinName.ToString())), GetTypeHash(OrderedLinkIndex(*PinText.Key, *Linked)));
							LinkHashes.Add(HashCombineFast(PinsHash, Texts[*LinkedIndex].Label));
						}
					}
				}
				LinkHashes.Sort();
				uint32 Label = Text.Label;
				for (const uint32 LinkHash : LinkHashes)
				{
					Label = HashCombineFast(Label, LinkHash);
				}
				Labels.Add(Label);
			}
			for (int32 Index = 0; Index < Texts.Num(); ++Index)
			{
				Texts[Index].Label = Labels[Index];
			}
			const int32 NewNumLabels = CountLabels();
			if (NewNumLabels == NumLabels)
			{
				break;
			}
			NumLabels = NewNumLabels;
		}

		TArray<int32> Order;
		TMap<FString, int32> NumWithTitle;
		for (int32 Index = 0; Index < Texts.Num(); ++Index)
		{
			Order.Add(Index);
			++NumWithTitle.FindOrAdd(Texts[Index].Title);
		}
		// Nodes left equal here are interchangeable, so either order gives the same text.
		Algo::StableSort(Order, [&Texts, &OwnTexts](int32 A, int32 B)
		{
			const int32 ByTitle = Texts[A].Title.Compare(Texts[B].Title, ESearchCase::CaseSensitive);
			if (ByTitle != 0)
			{
				return ByTitle < 0;
			}
			const int32 ByText = OwnTexts[A].Compare(OwnTexts[B], ESearchCase::CaseSensitive);
			return ByText != 0 ? ByText < 0 : Texts[A].Label < Texts[B].Label;
		});
		TMap<FString, int32> NumNamed;
		for (const int32 Index : Order)
		{
			FMacroNodeText& Text = Texts[Index];
			Text.Name = NumWithTitle[Text.Title] > 1
				? FString::Printf(TEXT("%s#%d"), *Text.Title, ++NumNamed.FindOrAdd(Text.Title))
				: Text.Title;
		}
	}

	/** One line per node, then its collapsed graphs' lines under its name, unsorted. */
	// VisitedGraphs ends the walk on a corrupt asset whose collapsed graphs contain each other.
	void AppendMacroGraphLines(const UEdGraph& Graph, TSet<const UEdGraph*>& VisitedGraphs, TArray<FString>& OutLines)
	{
		bool bAlreadyVisited = false;
		VisitedGraphs.Add(&Graph, &bAlreadyVisited);
		if (bAlreadyVisited)
		{
			return;
		}
		TArray<FMacroNodeText> Texts;
		for (const UEdGraphNode* Node : Graph.Nodes)
		{
			if (Node)
			{
				Texts.Add(MakeMacroNodeText(*Node, VisitedGraphs));
			}
		}
		NameMacroNodes(Texts);
		TMap<const UEdGraphNode*, FString> NameOfNode;
		for (const FMacroNodeText& Text : Texts)
		{
			NameOfNode.Add(Text.Node, Text.Name);
		}

		for (const FMacroNodeText& Text : Texts)
		{
			FString Line = Text.Name + Text.Details;
			for (const TPair<const UEdGraphPin*, FString>& PinText : Text.PinTexts)
			{
				Line += PinText.Value;
				TArray<FString> Links;
				const bool bOrdered = PinText.Key->LinkedTo.Num() > 1 && HasOrderedLinks(*PinText.Key);
				if (PinText.Key->Direction == EGPD_Output || bOrdered)
				{
					for (const UEdGraphPin* Linked : PinText.Key->LinkedTo)
					{
						if (const FString* LinkedName = Linked ? NameOfNode.Find(Linked->GetOwningNodeUnchecked()) : nullptr)
						{
							Links.Add(FString::Printf(TEXT("%s.%s"), **LinkedName, *Linked->PinName.ToString()));
						}
					}
				}
				if (!bOrdered)
				{
					Links.Sort(&LessCaseSensitive);
				}
				if (!Links.IsEmpty())
				{
					Line += (bOrdered ? TEXT(" <- ") : TEXT(" -> ")) + FString::Join(Links, TEXT(", "));
				}
				Line += TEXT(")");
			}
			OutLines.Add(MoveTemp(Line));
			for (const FString& SubGraphLine : Text.SubGraphLines)
			{
				OutLines.Add(FString::Printf(TEXT("%s / %s"), *Text.Name, *SubGraphLine));
			}
		}
	}

	/**
	 * A macro graph as one sorted line per node, for Diff: its name, its state and
	 * comment, then each pin with its direction, its type and its default value, or for an output the pins it
	 * links to. A call's target pin with several links also lists them in link order, as the call runs once per
	 * link in that order. A node's name is its title, numbered when several nodes share it, and a collapsed
	 * graph's lines follow under its node's name.
	 */
	FString MacroGraphText(const UEdGraph& Graph)
	{
		TArray<FString> Lines;
		TSet<const UEdGraph*> VisitedGraphs;
		AppendMacroGraphLines(Graph, VisitedGraphs, Lines);
		Lines.Sort(&LessCaseSensitive);
		return Lines.IsEmpty() ? FString() : FString::Join(Lines, TEXT("\n")) + TEXT("\n");
	}

	/** The collapsed graphs Diff reads as DSL, by the name GraphNames gives them. */
	TMap<FString, const UEdGraph*> CollapsedGraphsByName(UBlueprint* Blueprint)
	{
		TMap<FString, const UEdGraph*> Collapsed;
		for (const UE::GraphDsl::BlueprintDsl::FBlueprintDslGraphInfo& Info : UE::GraphDsl::BlueprintDsl::NativeOps().GetGraphInfos(Blueprint))
		{
			if (Info.bCollapsedGraph && Info.Graph)
			{
				Collapsed.Add(Info.Name, Info.Graph);
			}
		}
		return Collapsed;
	}

	/**
	 * A collapsed node's outputs, one line each with its direction, name and type. A collapsed graph's DSL
	 * shows an output only where an exit gives it a value, so an unwired output's type would not show.
	 */
	FString CollapsedOutputsText(const UEdGraph& Graph)
	{
		FString Text;
		if (const UK2Node_Composite* Collapsed = Cast<UK2Node_Composite>(Graph.GetOuter()))
		{
			for (const UEdGraphPin* Pin : Collapsed->Pins)
			{
				if (Pin && Pin->Direction == EGPD_Output)
				{
					Text += PinSignatureText(*Pin) + TEXT("\n");
				}
			}
		}
		return Text;
	}

	TMap<FString, const UEdGraph*> MacroGraphsByName(const UBlueprint& Blueprint)
	{
		TMap<FString, const UEdGraph*> Macros;
		for (const UEdGraph* Graph : Blueprint.MacroGraphs)
		{
			if (Graph)
			{
				Macros.Add(Graph->GetName(), Graph);
			}
		}
		return Macros;
	}
}  // namespace

FString UBlueprintDslToolset::Diff(const FString& OldAssetPath, const FString& NewAssetPath)
{
	UBlueprint* OldBlueprint = LoadBlueprintForDiff(OldAssetPath);
	if (!OldBlueprint)
	{
		return FString();
	}
	UBlueprint* NewBlueprint = LoadBlueprintForDiff(NewAssetPath);
	if (!NewBlueprint)
	{
		return FString();
	}
	for (UBlueprint* Blueprint : { OldBlueprint, NewBlueprint })
	{
		UE::GraphDsl::FGraphDslError Error;
		if (!UE::GraphDsl::BlueprintDsl::RequireBlueprint(Blueprint, Error))
		{
			UKismetSystemLibrary::RaiseScriptError(Error.FormatForModel());
			return FString();
		}
	}

	const TArray<FString> OldGraphs = GraphNames(OldBlueprint);
	const TArray<FString> NewGraphs = GraphNames(NewBlueprint);
	TArray<FString> AllGraphs = OldGraphs;
	for (const FString& Name : NewGraphs)
	{
		AllGraphs.AddUnique(Name);
	}

	const TMap<FString, const UEdGraph*> OldCollapsedGraphs = CollapsedGraphsByName(OldBlueprint);
	const TMap<FString, const UEdGraph*> NewCollapsedGraphs = CollapsedGraphsByName(NewBlueprint);
	FString Sections;
	for (const FString& Name : AllGraphs)
	{
		FString OldText;
		FString NewText;
		if ((OldGraphs.Contains(Name) && !ReadGraphText(OldBlueprint, Name, OldText))
			|| (NewGraphs.Contains(Name) && !ReadGraphText(NewBlueprint, Name, NewText)))
		{
			return FString();
		}
		const FString GraphDiff = DiffText(OldText, NewText);
		if (!GraphDiff.IsEmpty())
		{
			Sections += FString::Printf(TEXT("graph %s\n%s"), *Name, *GraphDiff);
		}
		const UEdGraph* const* OldCollapsed = OldCollapsedGraphs.Find(Name);
		const UEdGraph* const* NewCollapsed = NewCollapsedGraphs.Find(Name);
		const FString OutputsDiff = DiffText(OldCollapsed ? CollapsedOutputsText(**OldCollapsed) : FString(),
			NewCollapsed ? CollapsedOutputsText(**NewCollapsed) : FString());
		if (!OutputsDiff.IsEmpty())
		{
			Sections += FString::Printf(TEXT("collapsed %s outputs\n%s"), *Name, *OutputsDiff);
		}
	}

	const TMap<FString, const UEdGraph*> OldMacros = MacroGraphsByName(*OldBlueprint);
	const TMap<FString, const UEdGraph*> NewMacros = MacroGraphsByName(*NewBlueprint);
	TArray<FString> AllMacros;
	OldMacros.GetKeys(AllMacros);
	for (const TPair<FString, const UEdGraph*>& Macro : NewMacros)
	{
		AllMacros.AddUnique(Macro.Key);
	}
	AllMacros.Sort();
	for (const FString& Name : AllMacros)
	{
		const UEdGraph* const* OldMacro = OldMacros.Find(Name);
		const UEdGraph* const* NewMacro = NewMacros.Find(Name);
		const FString MacroDiff = DiffText(OldMacro ? MacroGraphText(**OldMacro) : FString(), NewMacro ? MacroGraphText(**NewMacro) : FString());
		if (!MacroDiff.IsEmpty())
		{
			Sections += FString::Printf(TEXT("macro %s\n%s"), *Name, *MacroDiff);
		}
	}

	const FString DefaultsDiff = DiffText(
		UE::ToolsetRegistry::ToCanonicalJsonString(CanonicalDefaults(OldBlueprint)),
		UE::ToolsetRegistry::ToCanonicalJsonString(CanonicalDefaults(NewBlueprint)));
	return DefaultsDiff + Sections;
}

FString UBlueprintDslToolset::FindNodeReferences(const FString& AssetPath, const FString& Query)
{
	constexpr int32 MaxMatches = 50;

	UBlueprint* Blueprint = LoadBlueprintForDiff(AssetPath);
	if (!Blueprint)
	{
		return FString();
	}
	UE::GraphDsl::FGraphDslError Error;
	if (!UE::GraphDsl::BlueprintDsl::RequireBlueprint(Blueprint, Error))
	{
		UKismetSystemLibrary::RaiseScriptError(Error.FormatForModel());
		return FString();
	}
	const TArray<UE::GraphDsl::BlueprintDsl::FBlueprintDslGraphInfo> Infos = UE::GraphDsl::BlueprintDsl::NativeOps().GetGraphInfos(Blueprint);
	// Event graph pages sort first, the main one leading, so this is the main page whenever it is served.
	const UE::GraphDsl::BlueprintDsl::FBlueprintDslGraphInfo* Searched = Infos.FindByPredicate(
		[](const UE::GraphDsl::BlueprintDsl::FBlueprintDslGraphInfo& Info) { return !Info.bFunctionGraph; });
	if (!Searched)
	{
		Searched = Infos.FindByPredicate(
			[](const UE::GraphDsl::BlueprintDsl::FBlueprintDslGraphInfo& Info) { return Info.bFunctionGraph; });
	}
	UEdGraph* Graph = Searched ? Searched->Graph : nullptr;
	if (!Graph)
	{
		UKismetSystemLibrary::RaiseScriptError(TEXT("This Blueprint has no event or function graph to search."));
		return FString();
	}

	const TArray<FBlueprintNodeReferenceMatch> Matches = UE::BlueprintReferences::FindNodeReferences(*Graph, Query);
	if (Matches.IsEmpty())
	{
		return FString::Printf(TEXT("No node references match \"%s\"."), *Query);
	}
	FString Result;
	for (int32 Index = 0; Index < Matches.Num() && Index < MaxMatches; ++Index)
	{
		const FBlueprintNodeReferenceMatch& Match = Matches[Index];
		Result += FString::Printf(TEXT("`%s` (palette: %s > %s)\n"), *Match.Reference, *Match.Category.ToString(), *Match.PaletteName.ToString());
	}
	if (Matches.Num() > MaxMatches)
	{
		Result += FString::Printf(TEXT("%d more matches; refine the query.\n"), Matches.Num() - MaxMatches);
	}
	return Result;
}

bool UBlueprintDslToolset::IsToolsetHidden_Implementation(const TScriptInterface<IToolsetPermissionProvider>& Provider) const
{
	return Provider->IsRestricted();
}
