// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDslTestStatementDomain.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GraphDslTestAsset.h"
#include "GraphDsl/DslFormatter.h"
#include "GraphDsl/DslParser.h"
#include "GraphDsl/DslReservedHeads.h"

namespace UE::GraphDsl
{
	namespace
	{
		const TCHAR* const ExecOutPin = TEXT("then");
		const TCHAR* const ExecInPin = TEXT("exec");

		FDslForm ParseText(const FString& Text)
		{
			TValueOrError<TArray<FDslForm>, FDslParseError> Result = FDslParser::Parse(Text);
			if (Result.HasError() || Result.GetValue().Num() == 0)
			{
				return FDslForm::MakeSymbol(Text);
			}
			return Result.GetValue()[0];
		}

		bool IsSignatureSection(const FDslForm& Form)
		{
			if (Form.Kind != EDslFormKind::List)
			{
				return false;
			}
			const FDslReservedHead* Reserved = FindReservedHead(Form.Head());
			return Reserved != nullptr && Reserved->bSignatureSection;
		}

		// A statement is (Type :key value ...); metadata pairs are accepted and ignored.
		bool ParseStatement(const FDslForm& Form, FTestDslNode& OutNode, FGraphDslError& OutError)
		{
			if (Form.Kind != EDslFormKind::List || Form.Items.IsEmpty() || Form.Items[0].Kind != EDslFormKind::Symbol
				|| Form.Items[0].IsKeyword() || IsSymbolNamed(Form.Items[0], TEXT("bind")))
			{
				OutError = FGraphDslError::Make(ErrorCodes::UnknownTopLevelForm, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("a statement is (Type :key value ...), got %s."), *DescribeForm(Form)), Form.Head(), Form.Line);
				return false;
			}
			OutNode.Type = Form.Items[0].StringValue;
			OutNode.Values.Reset();
			for (int32 Index = 1; Index < Form.Items.Num(); Index += 2)
			{
				const FDslForm& Key = Form.Items[Index];
				if (!Key.IsKeyword() || Index + 1 >= Form.Items.Num())
				{
					OutError = FGraphDslError::Make(ErrorCodes::MalformedBind, EGraphDslErrorKind::BadArgs,
						FString::Printf(TEXT("statement '%s' takes only :key value pairs."), *OutNode.Type), OutNode.Type, Form.Line);
					return false;
				}
				if (!Key.IsMetaKeyword())
				{
					OutNode.Values.Add(FTestDslNodeValue{ Key.KeywordBody(), FDslFormatter::FormatInline(Form.Items[Index + 1]) });
				}
			}
			return true;
		}

		FString EntryWhere(const FString& Head, const FString& Name)
		{
			return FString::Printf(TEXT(" @%s %s"), *Head, *Name);
		}

		TArray<FTestDslEdge> ChainEdges(const TArray<FTestDslNode>& Nodes)
		{
			TArray<FTestDslEdge> Edges;
			for (int32 Index = 1; Index < Nodes.Num(); ++Index)
			{
				Edges.Add(FTestDslEdge{ Nodes[Index - 1].Id, ExecOutPin, Nodes[Index].Id, ExecInPin });
			}
			return Edges;
		}

		bool SameEdge(const FTestDslEdge& A, const FTestDslEdge& B)
		{
			return A.SrcNode == B.SrcNode && A.SrcPin == B.SrcPin && A.DstNode == B.DstNode && A.DstPin == B.DstPin;
		}

		FTestDslEntry* FindEntry(UGraphDslTestAsset& Asset, const FString& Head, const FString& Name)
		{
			return Asset.Entries.FindByPredicate([&Head, &Name](const FTestDslEntry& Entry)
			{
				return Entry.Head.Equals(Head, ESearchCase::IgnoreCase) && Entry.Name.Equals(Name, ESearchCase::IgnoreCase);
			});
		}

		void UpsertEntry(UGraphDslTestAsset& Asset, FTestDslEntry&& NewEntry)
		{
			if (FTestDslEntry* Existing = FindEntry(Asset, NewEntry.Head, NewEntry.Name))
			{
				*Existing = MoveTemp(NewEntry);
			}
			else
			{
				Asset.Entries.Add(MoveTemp(NewEntry));
			}
		}
	}

	FTestStatementGraphDslDomain::FTestStatementGraphDslDomain()
	{
		Info.DomainName = FName(TEXT("TestStatementGraph"));
		Info.AssetClasses = { UGraphDslTestAsset::StaticClass() };
		Info.ContainerHeads = { TEXT("event"), TEXT("fn") };
		Info.Vocabulary = { TEXT("event"), TEXT("fn") };
		Info.DialectDocs = TEXT("Statement test domain: (event|fn Name signature... (Type :key value)...) with statements chained in order.");
		Info.bExecStatementBodies = true;
		Info.bStatementMatching = true;
		Info.bDomainOwnsLayout = true;
	}

	FString FTestStatementGraphDslDomain::NextNodeId()
	{
		return FString::Printf(TEXT("n%d"), ++NodeSerial);
	}

	bool FTestStatementGraphDslDomain::Raise(UObject* Asset, const FString& /*Scope*/, TArray<FDslForm>& OutForms, FGraphDslError& OutError)
	{
		const UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
		if (TestAsset == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("Raise: bad asset."));
			return false;
		}
		OutForms.Reset();
		for (const FTestDslEntry& Entry : TestAsset->Entries)
		{
			TArray<FDslForm> Items;
			Items.Add(FDslForm::MakeSymbol(Entry.Head));
			Items.Add(FDslForm::MakeSymbol(Entry.Name));
			for (const FString& Section : Entry.Signature)
			{
				Items.Add(ParseText(Section));
			}

			// Statements raise in chain order, so a wrong edge shows up in the text.
			TArray<const FTestDslNode*> Ordered;
			const FTestDslNode* Current = Entry.Nodes.FindByPredicate([&Entry](const FTestDslNode& Node)
			{
				return !Entry.Edges.ContainsByPredicate([&Node](const FTestDslEdge& Edge) { return Edge.DstNode == Node.Id; });
			});
			while (Current != nullptr && !Ordered.Contains(Current))
			{
				Ordered.Add(Current);
				const FTestDslEdge* Next = Entry.Edges.FindByPredicate([Current](const FTestDslEdge& Edge) { return Edge.SrcNode == Current->Id; });
				Current = Next != nullptr
					? Entry.Nodes.FindByPredicate([Next](const FTestDslNode& Node) { return Node.Id == Next->DstNode; })
					: nullptr;
			}
			for (const FTestDslNode& Node : Entry.Nodes)
			{
				if (!Ordered.Contains(&Node))
				{
					Ordered.Add(&Node);
				}
			}

			for (const FTestDslNode* Node : Ordered)
			{
				TArray<FDslForm> NodeItems;
				NodeItems.Add(FDslForm::MakeSymbol(Node->Type));
				for (const FTestDslNodeValue& Value : Node->Values)
				{
					NodeItems.Add(FDslForm::MakeSymbol(FString::Printf(TEXT(":%s"), *Value.Key)));
					NodeItems.Add(ParseText(Value.ValueText));
				}
				FDslForm Statement = FDslForm::MakeList(MoveTemp(NodeItems));
				Statement.InternalNodeId = Node->Id;
				Items.Add(MoveTemp(Statement));
			}
			OutForms.Add(FDslForm::MakeList(MoveTemp(Items)));
		}
		return true;
	}

	bool FTestStatementGraphDslDomain::LowerEntryForm(const FDslForm& Form, FTestDslEntry& OutEntry, FGraphDslError& OutError)
	{
		if (Form.Kind != EDslFormKind::List || Form.Items.Num() < 2 || Form.Items[1].Kind != EDslFormKind::Symbol)
		{
			OutError = FGraphDslError::Make(ErrorCodes::MalformedBind, EGraphDslErrorKind::BadArgs,
				TEXT("an entry is (event|fn Name body...)."), Form.Head(), Form.Line);
			return false;
		}
		OutEntry.Head = Form.Head();
		OutEntry.Name = Form.Items[1].StringValue;
		for (int32 Index = 2; Index < Form.Items.Num(); ++Index)
		{
			const FDslForm& Item = Form.Items[Index];
			if (IsSignatureSection(Item))
			{
				OutEntry.Signature.Add(FDslFormatter::FormatInline(Item));
				continue;
			}
			FTestDslNode Node;
			if (!ParseStatement(Item, Node, OutError))
			{
				return false;
			}
			Node.Id = NextNodeId();
			Node.Name = Node.Id;
			OutEntry.Nodes.Add(MoveTemp(Node));
		}
		OutEntry.Edges = ChainEdges(OutEntry.Nodes);
		return true;
	}

	bool FTestStatementGraphDslDomain::Lower(UObject* Asset, const FString& /*Scope*/, const TArray<FDslForm>& Forms, TArray<FString>& /*OutWarnings*/, FGraphDslError& OutError)
	{
		CallLog.Add(TEXT("Lower"));
		UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
		if (TestAsset == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("Lower: bad asset."));
			return false;
		}
		TArray<FTestDslEntry> NewEntries;
		for (const FDslForm& Form : Forms)
		{
			if (!LowerEntryForm(Form, NewEntries.AddDefaulted_GetRef(), OutError))
			{
				return false;
			}
		}
		TestAsset->Modify();
		for (FTestDslEntry& Entry : NewEntries)
		{
			UpsertEntry(*TestAsset, MoveTemp(Entry));
		}
		++TestAsset->ChangeCounter;
		return true;
	}

	EGraphDslOpResult FTestStatementGraphDslDomain::LowerEntry(UObject* Asset, const FGraphDslOpContext& Ctx, const FDslForm& EntryForm, TArray<FString>& /*OutWarnings*/, FGraphDslError& OutError)
	{
		UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
		if (TestAsset == nullptr)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		CallLog.Add(TEXT("LowerEntry") + EntryWhere(Ctx.EntryHead, Ctx.Entry));
		FTestDslEntry NewEntry;
		if (!LowerEntryForm(EntryForm, NewEntry, OutError))
		{
			return EGraphDslOpResult::Failed;
		}
		TestAsset->Modify();
		UpsertEntry(*TestAsset, MoveTemp(NewEntry));
		++TestAsset->ChangeCounter;
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FTestStatementGraphDslDomain::LowerEntryMatched(
		UObject* Asset,
		const FGraphDslOpContext& Ctx,
		const FDslForm& BaselineEntry,
		const FDslForm& EntryForm,
		TConstArrayView<FStatementMatch> Matches,
		TArray<FString>& /*OutWarnings*/,
		FGraphDslError& OutError)
	{
		UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
		FTestDslEntry* Entry = TestAsset != nullptr ? FindEntry(*TestAsset, Ctx.EntryHead, Ctx.Entry) : nullptr;
		if (Entry == nullptr)
		{
			return EGraphDslOpResult::NotImplemented;
		}
		const FString Where = EntryWhere(Ctx.EntryHead, Ctx.Entry);

		// Resolve and validate everything first; NotImplemented is only allowed before mutating.
		auto LiveNode = [Entry, &BaselineEntry](int32 BaselineIndex) -> const FTestDslNode*
		{
			if (!BaselineEntry.Items.IsValidIndex(BaselineIndex))
			{
				return nullptr;
			}
			const FString& Id = BaselineEntry.Items[BaselineIndex].InternalNodeId;
			return Entry->Nodes.FindByPredicate([&Id](const FTestDslNode& Node) { return !Id.IsEmpty() && Node.Id == Id; });
		};

		TArray<FTestDslNode> NewNodes;
		TArray<FString> CreateOps, ValueOps, DeleteOps;
		for (const FStatementMatch& Match : Matches)
		{
			const FTestDslNode* Live = Match.Kind != EStatementMatchKind::Added ? LiveNode(Match.BaselineIndex) : nullptr;
			if (Match.Kind != EStatementMatchKind::Added && Live == nullptr)
			{
				return EGraphDslOpResult::NotImplemented;
			}
			if (Match.Kind == EStatementMatchKind::Removed)
			{
				DeleteOps.Add(FString::Printf(TEXT("DeleteNode(%s)"), *Live->Id) + Where);
				continue;
			}
			if (!EntryForm.Items.IsValidIndex(Match.DesiredIndex))
			{
				return EGraphDslOpResult::NotImplemented;
			}
			FTestDslNode Desired;
			if (!ParseStatement(EntryForm.Items[Match.DesiredIndex], Desired, OutError))
			{
				return EGraphDslOpResult::Failed;
			}
			if (Match.Kind == EStatementMatchKind::Added)
			{
				Desired.Id = NextNodeId();
				Desired.Name = Desired.Id;
				CreateOps.Add(FString::Printf(TEXT("CreateNode(%s)"), *Desired.Id) + Where);
				NewNodes.Add(MoveTemp(Desired));
				continue;
			}
			if (Desired.Type != Live->Type)
			{
				return EGraphDslOpResult::NotImplemented;
			}
			FTestDslNode Kept = *Live;
			if (Match.Kind == EStatementMatchKind::Changed)
			{
				for (const FTestDslNodeValue& Value : Desired.Values)
				{
					const FTestDslNodeValue* Old = Live->Values.FindByPredicate([&Value](const FTestDslNodeValue& Candidate) { return Candidate.Key == Value.Key; });
					if (Old == nullptr || Old->ValueText != Value.ValueText)
					{
						ValueOps.Add(FString::Printf(TEXT("SetValue(%s.%s)"), *Live->Id, *Value.Key) + Where);
					}
				}
				for (const FTestDslNodeValue& Old : Live->Values)
				{
					if (!Desired.Values.ContainsByPredicate([&Old](const FTestDslNodeValue& Candidate) { return Candidate.Key == Old.Key; }))
					{
						ValueOps.Add(FString::Printf(TEXT("ClearValue(%s.%s)"), *Live->Id, *Old.Key) + Where);
					}
				}
				Kept.Values = MoveTemp(Desired.Values);
			}
			NewNodes.Add(MoveTemp(Kept));
		}

		const TArray<FTestDslEdge> NewEdges = ChainEdges(NewNodes);
		TArray<FString> DisconnectOps, ConnectOps;
		for (const FTestDslEdge& Edge : Entry->Edges)
		{
			if (!NewEdges.ContainsByPredicate([&Edge](const FTestDslEdge& Candidate) { return SameEdge(Edge, Candidate); }))
			{
				DisconnectOps.Add(FString::Printf(TEXT("Disconnect(%s->%s)"), *Edge.SrcNode, *Edge.DstNode) + Where);
			}
		}
		for (const FTestDslEdge& Edge : NewEdges)
		{
			if (!Entry->Edges.ContainsByPredicate([&Edge](const FTestDslEdge& Candidate) { return SameEdge(Edge, Candidate); }))
			{
				ConnectOps.Add(FString::Printf(TEXT("Connect(%s->%s)"), *Edge.SrcNode, *Edge.DstNode) + Where);
			}
		}

		const bool bChanged = !CreateOps.IsEmpty() || !ValueOps.IsEmpty() || !DeleteOps.IsEmpty()
			|| !DisconnectOps.IsEmpty() || !ConnectOps.IsEmpty();
		if (bChanged)
		{
			TestAsset->Modify();
			Entry->Nodes = MoveTemp(NewNodes);
			Entry->Edges = NewEdges;
			++TestAsset->ChangeCounter;
		}
		CallLog.Append(CreateOps);
		CallLog.Append(ValueOps);
		CallLog.Append(DisconnectOps);
		CallLog.Append(ConnectOps);
		CallLog.Append(DeleteOps);
		++MatchedLowerCount;
		LastMatches = TArray<FStatementMatch>(Matches.GetData(), Matches.Num());
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslDeleteEntry FTestStatementGraphDslDomain::DeleteEntry(UObject* Asset, const FString& /*Scope*/, const FString& Head, const FString& Name, FGraphDslError& /*OutError*/)
	{
		UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
		if (TestAsset == nullptr)
		{
			return EGraphDslDeleteEntry::NotSupported;
		}
		CallLog.Add(TEXT("DeleteEntry") + EntryWhere(Head, Name));
		const int32 Index = TestAsset->Entries.IndexOfByPredicate([&Head, &Name](const FTestDslEntry& Entry)
		{
			return Entry.Head.Equals(Head, ESearchCase::IgnoreCase) && Entry.Name.Equals(Name, ESearchCase::IgnoreCase);
		});
		if (Index == INDEX_NONE)
		{
			return EGraphDslDeleteEntry::NotFound;
		}
		TestAsset->Modify();
		TestAsset->Entries.RemoveAt(Index);
		++TestAsset->ChangeCounter;
		return EGraphDslDeleteEntry::Deleted;
	}

	EGraphDslOpResult FTestStatementGraphDslDomain::ReconcileCommentBoxes(UObject* /*Asset*/, const FGraphDslOpContext& /*Ctx*/, TConstArrayView<FDslForm> /*Forms*/, FGraphDslError& /*OutError*/)
	{
		return EGraphDslOpResult::Succeeded;
	}

	bool FTestStatementGraphDslDomain::VerifyAfterMutation(UObject* Asset, const FString& /*Scope*/, FGraphDslError& OutError)
	{
		const UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
		if (TestAsset == nullptr)
		{
			return true;
		}
		for (const FTestDslEntry& Entry : TestAsset->Entries)
		{
			const TArray<FTestDslEdge> Expected = ChainEdges(Entry.Nodes);
			bool bChain = Expected.Num() == Entry.Edges.Num();
			for (int32 Index = 0; bChain && Index < Expected.Num(); ++Index)
			{
				bChain = Entry.Edges.ContainsByPredicate([&Expected, Index](const FTestDslEdge& Edge) { return SameEdge(Edge, Expected[Index]); });
			}
			if (!bChain)
			{
				OutError = FGraphDslError::Make(ErrorCodes::InternalInvariant, EGraphDslErrorKind::Internal,
					FString::Printf(TEXT("entry '%s' is not one exec chain through its statements."), *Entry.Name));
				return false;
			}
		}
		return true;
	}

	uint64 FTestStatementGraphDslDomain::GetChangeCounter(UObject* Asset) const
	{
		const UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
		return TestAsset != nullptr ? TestAsset->ChangeCounter : 0;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
