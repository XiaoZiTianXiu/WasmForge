// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Editor.h"
#include "GraphDsl/DslFormatter.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslParser.h"
#include "GraphDsl/DslRefs.h"
#include "GraphDsl/GraphDslSchemaForms.h"
#include "GraphDsl/GraphDslService.h"
#include "GraphDsl/GraphDslTestKit.h"
#include "Tests/GraphDslTestFixture.h"
#include "Tests/TestDomain/GraphDslTestAsset.h"
#include "Tests/TestDomain/GraphDslTestDomain.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

using namespace UE::GraphDsl;

namespace ServiceEntryTest
{
	/**
	 * In-memory domain for named `(group|cluster Name ...)` entries. It supports entry rebuilding,
	 * entry-local node IDs, deletion, and comment boxes. Each comment header owns the remaining
	 * binds, so boxed binds appear at the end of an entry.
	 */
	class FEntryTestGraphDslDomain : public IGraphDslDomain
	{
	public:
		FEntryTestGraphDslDomain()
		{
			Info.DomainName = FName(TEXT("EntryTestGraph"));
			Info.AssetClasses = { UGraphDslTestAsset::StaticClass() };
			Info.ContainerHeads = { TEXT("group"), TEXT("cluster") };
			Info.Vocabulary = { TEXT("group"), TEXT("cluster") };
			Info.DialectDocs = TEXT("Entry test domain: (group|cluster Name (bind ...)) with inline edge refs.");
			// Raise emits every :!pos itself, so injected auto-layout must stay off.
			Info.bDomainOwnsLayout = true;
		}

		virtual const FGraphDslDomainInfo& GetInfo() const override { return Info; }

		// Operations in invocation order.
		TArray<FString> CallLog;

		// Configurable results returned by each call until reset.
		EGraphDslOpResult LowerEntryResult = EGraphDslOpResult::Succeeded;
		EGraphDslOpResult ReconcileResult = EGraphDslOpResult::Succeeded;

		// InternalNodeIds stamped on the binds of the last reconciled entry.
		TArray<FString> LastReconcileBindIds;

		// Folds Head in too, so a same-named entry under a different head cannot collide.
		static FString EntryNodeId(const FString& Head, const FString& EntryName, const FString& BindName)
		{
			return FString::Printf(TEXT("eid_%s_%s_%s"), *Head, *EntryName, *BindName);
		}

		virtual bool Raise(UObject* Asset, const FString& /*Scope*/, TArray<FDslForm>& OutForms, FGraphDslError& OutError) override
		{
			CallLog.Add(TEXT("Raise"));
			UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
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
				for (const FTestDslNode& Node : Entry.Nodes)
				{
					TArray<FDslForm> NodeItems;
					NodeItems.Add(FDslForm::MakeSymbol(Node.Type));
					for (const FTestDslNodeValue& Value : Node.Values)
					{
						NodeItems.Add(FDslForm::MakeSymbol(FString::Printf(TEXT(":%s"), *Value.Key)));
						NodeItems.Add(ParseValueText(Value.ValueText));
					}
					// Incoming edges emit inline per pin; fan-in keeps stored edge order.
					TArray<FString> Pins;
					TMap<FString, TArray<FString>> RefsByPin;
					for (const FTestDslEdge& Edge : Entry.Edges)
					{
						if (!Edge.DstNode.Equals(Node.Name, ESearchCase::CaseSensitive))
						{
							continue;
						}
						TArray<FString>& Refs = RefsByPin.FindOrAdd(Edge.DstPin);
						if (Refs.Num() == 0)
						{
							Pins.Add(Edge.DstPin);
						}
						Refs.Add(Edge.SrcPin == TEXT("out")
							? Edge.SrcNode
							: FString::Printf(TEXT("%s.%s"), *Edge.SrcNode, *Edge.SrcPin));
					}
					Pins.Sort();
					for (const FString& Pin : Pins)
					{
						const TArray<FString>& Refs = RefsByPin.FindChecked(Pin);
						NodeItems.Add(FDslForm::MakeSymbol(FString::Printf(TEXT(":%s"), *Pin)));
						if (Refs.Num() == 1)
						{
							NodeItems.Add(FDslForm::MakeSymbol(Refs[0]));
						}
						else
						{
							TArray<FDslForm> WireItems;
							WireItems.Add(FDslForm::MakeSymbol(TEXT("wire")));
							for (const FString& Ref : Refs)
							{
								WireItems.Add(FDslForm::MakeSymbol(Ref));
							}
							NodeItems.Add(FDslForm::MakeList(MoveTemp(WireItems)));
						}
					}
					Meta::AppendPos(NodeItems, Node.Pos);
					FDslForm Bind = FDslForm::MakeList({
						FDslForm::MakeSymbol(TEXT("bind")),
						FDslForm::MakeSymbol(Node.Name),
						FDslForm::MakeList(MoveTemp(NodeItems)),
					});
					Bind.InternalNodeId = Node.Id;
					// The first member of each comment group carries the header.
					for (const FTestDslComment& Comment : Entry.Comments)
					{
						if (Comment.Nodes.Num() > 0 && Comment.Nodes[0].Equals(Node.Name, ESearchCase::CaseSensitive))
						{
							Comment.Text.ParseIntoArray(Bind.LeadingCommentLines, TEXT("\n"), /*bCullEmpty=*/false);
							if (Bind.LeadingCommentLines.Num() == 0)
							{
								Bind.LeadingCommentLines.Add(FString());
							}
						}
					}
					Items.Add(MoveTemp(Bind));
				}
				OutForms.Add(FDslForm::MakeList(MoveTemp(Items)));
			}
			return true;
		}

		virtual bool Lower(UObject* Asset, const FString& /*Scope*/, const TArray<FDslForm>& Forms, TArray<FString>& /*OutWarnings*/, FGraphDslError& OutError) override
		{
			CallLog.Add(TEXT("Lower"));
			UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
			if (TestAsset == nullptr)
			{
				OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("Lower: bad asset."));
				return false;
			}
			TestAsset->Modify();
			for (const FDslForm& Form : Forms)
			{
				FTestDslEntry NewEntry;
				if (!LowerEntryForm(Form, NewEntry, OutError))
				{
					return false;
				}
				UpsertEntry(*TestAsset, MoveTemp(NewEntry));
			}
			++TestAsset->ChangeCounter;
			return true;
		}

		virtual EGraphDslOpResult LowerEntry(UObject* Asset, const FGraphDslOpContext& Ctx, const FDslForm& EntryForm, TArray<FString>& /*OutWarnings*/, FGraphDslError& OutError) override
		{
			CallLog.Add(FString::Printf(TEXT("LowerEntry(%s)"), *Ctx.Entry));
			if (LowerEntryResult == EGraphDslOpResult::NotImplemented)
			{
				return EGraphDslOpResult::NotImplemented;
			}
			if (LowerEntryResult == EGraphDslOpResult::Failed)
			{
				OutError = FGraphDslError::Make(FName(TEXT("test-injected")), EGraphDslErrorKind::ApplyFailed, TEXT("Injected LowerEntry failure."));
				return EGraphDslOpResult::Failed;
			}
			UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
			if (TestAsset == nullptr)
			{
				return EGraphDslOpResult::NotImplemented;
			}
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

		virtual EGraphDslDeleteEntry DeleteEntry(UObject* Asset, const FString& /*Scope*/, const FString& Head, const FString& Name, FGraphDslError& /*OutError*/) override
		{
			CallLog.Add(FString::Printf(TEXT("DeleteEntry(%s %s)"), *Head, *Name));
			UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
			if (TestAsset == nullptr)
			{
				return EGraphDslDeleteEntry::NotSupported;
			}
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

		virtual EGraphDslOpResult CreateNode(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& BindName, const FDslForm& NodeForm, FString& OutNodeId, FGraphDslError& OutError) override
		{
			CallLog.Add(FString::Printf(TEXT("CreateNode(%s in %s)"), *BindName, *Ctx.Entry));
			UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
			FTestDslEntry* Entry = TestAsset != nullptr ? FindEntry(*TestAsset, Ctx.EntryHead, Ctx.Entry) : nullptr;
			if (Entry == nullptr)
			{
				OutError = FGraphDslError::Make(ErrorCodes::UnknownNodeId, EGraphDslErrorKind::ApplyFailed,
					FString::Printf(TEXT("CreateNode: no entry named '%s'."), *Ctx.Entry));
				return EGraphDslOpResult::Failed;
			}
			TestAsset->Modify();
			FTestDslNode Node;
			Node.Name = BindName;
			Node.Type = NodeForm.Head();
			for (int32 Index = 1; Index < NodeForm.Items.Num(); ++Index)
			{
				const FDslForm& Item = NodeForm.Items[Index];
				if (!Item.IsKeyword() || Index + 1 >= NodeForm.Items.Num())
				{
					continue;
				}
				const FDslForm& ValueForm = NodeForm.Items[Index + 1];
				if (Item.StringValue == Meta::PosToken)
				{
					Refs::TryParsePosValue(ValueForm, Node.Pos);
				}
				else if (!Item.IsMetaKeyword())
				{
					// Create forms carry literals only; references arrive as Connect deltas.
					Node.Values.Add(FTestDslNodeValue{ Item.KeywordBody(), FDslFormatter::FormatInline(ValueForm) });
				}
				++Index;
			}
			Node.Id = EntryNodeId(Entry->Head, Entry->Name, BindName);
			OutNodeId = Node.Id;
			Entry->Nodes.Add(MoveTemp(Node));
			++TestAsset->ChangeCounter;
			return EGraphDslOpResult::Succeeded;
		}

		virtual EGraphDslOpResult Connect(UObject* Asset, const FGraphDslOpContext& Ctx, const FGraphDslEndpoint& Src, const FGraphDslEndpoint& Dst, FGraphDslError& OutError) override
		{
			CallLog.Add(FString::Printf(TEXT("Connect(%s.%s->%s.%s in %s)"),
				*Src.NodeId, *Src.Pin, *Dst.NodeId, *Dst.Pin, *Ctx.Entry));
			UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
			FTestDslEntry* Entry = TestAsset != nullptr ? FindEntry(*TestAsset, Ctx.EntryHead, Ctx.Entry) : nullptr;
			if (Entry == nullptr)
			{
				OutError = FGraphDslError::Make(ErrorCodes::UnknownNodeId, EGraphDslErrorKind::ApplyFailed,
					FString::Printf(TEXT("Connect: no entry named '%s'."), *Ctx.Entry));
				return EGraphDslOpResult::Failed;
			}
			// Reject node IDs that belong to a sibling entry.
			const FString SrcName = NameByIdIn(*Entry, Src.NodeId);
			const FString DstName = NameByIdIn(*Entry, Dst.NodeId);
			if (SrcName.IsEmpty() || DstName.IsEmpty())
			{
				OutError = FGraphDslError::Make(ErrorCodes::UnknownNodeId, EGraphDslErrorKind::ApplyFailed,
					FString::Printf(TEXT("Connect: id '%s' is not a node of entry '%s'."),
						SrcName.IsEmpty() ? *Src.NodeId : *Dst.NodeId, *Entry->Name));
				return EGraphDslOpResult::Failed;
			}
			TestAsset->Modify();
			Entry->Edges.Add(FTestDslEdge{ SrcName, Src.Pin.IsEmpty() ? FString(TEXT("out")) : Src.Pin, DstName, Dst.Pin });
			++TestAsset->ChangeCounter;
			return EGraphDslOpResult::Succeeded;
		}

		virtual EGraphDslOpResult ReconcileCommentBoxes(UObject* Asset, const FGraphDslOpContext& Ctx, TConstArrayView<FDslForm> Forms, FGraphDslError& OutError) override
		{
			CallLog.Add(FString::Printf(TEXT("Reconcile(%s)"), *Ctx.Entry));
			LastReconcileBindIds.Reset();
			for (const FDslForm& Form : Forms)
			{
				for (const FDslForm& Item : Form.Items)
				{
					if (Item.Head().Equals(TEXT("bind"), ESearchCase::CaseSensitive))
					{
						LastReconcileBindIds.Add(Item.InternalNodeId);
					}
				}
			}
			if (ReconcileResult == EGraphDslOpResult::NotImplemented)
			{
				return EGraphDslOpResult::NotImplemented;
			}
			if (ReconcileResult == EGraphDslOpResult::Failed)
			{
				OutError = FGraphDslError::Make(FName(TEXT("test-injected")), EGraphDslErrorKind::ApplyFailed, TEXT("Injected reconcile failure."));
				return EGraphDslOpResult::Failed;
			}
			UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
			FTestDslEntry* Entry = TestAsset != nullptr ? FindEntry(*TestAsset, Ctx.EntryHead, Ctx.Entry) : nullptr;
			if (Entry == nullptr)
			{
				return EGraphDslOpResult::NotImplemented;
			}
			// Rebuild comment groups from the received forms, resolving stamped IDs to live names.
			TArray<FTestDslComment> NewComments;
			int32 CurrentGroup = INDEX_NONE;
			for (const FDslForm& Form : Forms)
			{
				for (const FDslForm& Item : Form.Items)
				{
					if (Item.LeadingCommentLines.Num() > 0)
					{
						FTestDslComment Group;
						Group.Text = FString::Join(Item.LeadingCommentLines, TEXT("\n"));
						CurrentGroup = NewComments.Add(MoveTemp(Group));
					}
					if (!Item.Head().Equals(TEXT("bind"), ESearchCase::CaseSensitive))
					{
						continue;
					}
					const FString LiveName = NameByIdIn(*Entry, Item.InternalNodeId);
					if (LiveName.IsEmpty())
					{
						return EGraphDslOpResult::NotImplemented;
					}
					if (CurrentGroup != INDEX_NONE)
					{
						NewComments[CurrentGroup].Nodes.Add(LiveName);
					}
				}
			}
			NewComments.RemoveAll([](const FTestDslComment& Group) { return Group.Nodes.Num() == 0; });
			TestAsset->Modify();
			Entry->Comments = MoveTemp(NewComments);
			++TestAsset->ChangeCounter;
			return EGraphDslOpResult::Succeeded;
		}

		virtual bool GetNodeSchema(UObject* /*Asset*/, const FString& NodeType, FGraphDslNodeSchema& OutSchema, FGraphDslError& /*OutError*/) const override
		{
			// "mode" changes the node shape, so edits to it rebuild the entry.
			OutSchema = Schema::MakeNodeSchema(NodeType,
				{ Schema::MakeDecl(TEXT("in"), TEXT("any")) },
				{ Schema::MakeDecl(TEXT("out"), TEXT("any")) },
				{}, { TEXT("mode") });
			return true;
		}

		virtual uint64 GetChangeCounter(UObject* Asset) const override
		{
			const UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
			return TestAsset != nullptr ? TestAsset->ChangeCounter : 0;
		}

	private:
		FGraphDslDomainInfo Info;

		static FDslForm ParseValueText(const FString& ValueText)
		{
			TValueOrError<TArray<FDslForm>, FDslParseError> Result = FDslParser::Parse(ValueText);
			if (Result.HasError() || Result.GetValue().Num() == 0)
			{
				return FDslForm::MakeSymbol(ValueText);
			}
			return Result.GetValue()[0];
		}

		static FTestDslEntry* FindEntry(UGraphDslTestAsset& Asset, const FString& Head, const FString& Name)
		{
			return Asset.Entries.FindByPredicate([&Head, &Name](const FTestDslEntry& Entry)
			{
				return Entry.Head.Equals(Head, ESearchCase::CaseSensitive)
					&& Entry.Name.Equals(Name, ESearchCase::CaseSensitive);
			});
		}

		static FString NameByIdIn(const FTestDslEntry& Entry, const FString& NodeId)
		{
			const FTestDslNode* Node = Entry.Nodes.FindByPredicate([&NodeId](const FTestDslNode& Candidate)
			{
				return Candidate.Id.Equals(NodeId, ESearchCase::CaseSensitive);
			});
			return Node != nullptr ? Node->Name : FString();
		}

		static void UpsertEntry(UGraphDslTestAsset& Asset, FTestDslEntry&& NewEntry)
		{
			// Entries are keyed like tombstones: declared head plus case-folded name.
			const int32 Existing = Asset.Entries.IndexOfByPredicate([&NewEntry](const FTestDslEntry& Entry)
			{
				return Entry.Head.Equals(NewEntry.Head, ESearchCase::IgnoreCase)
					&& Entry.Name.Equals(NewEntry.Name, ESearchCase::IgnoreCase);
			});
			if (Existing != INDEX_NONE)
			{
				Asset.Entries[Existing] = MoveTemp(NewEntry);
			}
			else
			{
				Asset.Entries.Add(MoveTemp(NewEntry));
			}
		}

		bool LowerEntryForm(const FDslForm& Form, FTestDslEntry& OutEntry, FGraphDslError& OutError) const
		{
			if (Form.Kind != EDslFormKind::List || Form.Items.Num() < 2 || Form.Items[1].Kind != EDslFormKind::Symbol)
			{
				OutError = FGraphDslError::Make(ErrorCodes::MalformedBind, EGraphDslErrorKind::BadArgs,
					TEXT("an entry is (group|cluster Name body...)."), Form.Head(), Form.Line);
				return false;
			}
			OutEntry.Head = Form.Head();
			OutEntry.Name = Form.Items[1].StringValue;

			TSet<FDslName> BindNames;
			for (int32 Index = 2; Index < Form.Items.Num(); ++Index)
			{
				const FDslForm& Item = Form.Items[Index];
				if (Item.Head().Equals(TEXT("bind"), ESearchCase::CaseSensitive)
					&& Item.Items.Num() >= 2 && Item.Items[1].Kind == EDslFormKind::Symbol)
				{
					BindNames.Add(FDslName(Item.Items[1].StringValue));
				}
			}

			int32 CurrentGroup = INDEX_NONE;
			for (int32 Index = 2; Index < Form.Items.Num(); ++Index)
			{
				const FDslForm& Item = Form.Items[Index];
				if (Item.LeadingCommentLines.Num() > 0)
				{
					FTestDslComment Group;
					Group.Text = FString::Join(Item.LeadingCommentLines, TEXT("\n"));
					CurrentGroup = OutEntry.Comments.Add(MoveTemp(Group));
				}
				const FString Head = Item.Head();
				if (Head == TEXT("bind"))
				{
					if (Item.Items.Num() < 3 || Item.Items[2].Kind != EDslFormKind::List)
					{
						OutError = FGraphDslError::Make(ErrorCodes::MalformedBind, EGraphDslErrorKind::BadArgs,
							TEXT("bind needs a name and a node form."), Head, Item.Line);
						return false;
					}
					const FDslForm& NodeForm = Item.Items[2];
					FTestDslNode Node;
					Node.Name = Item.Items[1].StringValue;
					Node.Type = NodeForm.Head();
					for (int32 ArgIndex = 1; ArgIndex < NodeForm.Items.Num(); ++ArgIndex)
					{
						const FDslForm& Arg = NodeForm.Items[ArgIndex];
						if (!Arg.IsKeyword() || ArgIndex + 1 >= NodeForm.Items.Num())
						{
							continue;
						}
						const FDslForm& ValueForm = NodeForm.Items[ArgIndex + 1];
						if (Arg.StringValue == Meta::PosToken)
						{
							Refs::TryParsePosValue(ValueForm, Node.Pos);
						}
						else if (!Arg.IsMetaKeyword())
						{
							if (Refs::IsPlainNodeRef(ValueForm, BindNames))
							{
								FString SrcNode, SrcPin;
								Refs::SplitDottedRef(ValueForm.StringValue, SrcNode, SrcPin);
								OutEntry.Edges.Add(FTestDslEdge{
									SrcNode, SrcPin.IsEmpty() ? FString(TEXT("out")) : SrcPin, Node.Name, Arg.KeywordBody() });
							}
							else if (ValueForm.Kind == EDslFormKind::List
								&& ValueForm.Head().Equals(TEXT("wire"), ESearchCase::CaseSensitive))
							{
								// A wire list adds one edge per source, in list order.
								for (int32 RefIndex = 1; RefIndex < ValueForm.Items.Num(); ++RefIndex)
								{
									const FDslForm& Ref = ValueForm.Items[RefIndex];
									if (!Refs::IsPlainNodeRef(Ref, BindNames))
									{
										OutError = FGraphDslError::Make(ErrorCodes::UnknownReference, EGraphDslErrorKind::BadArgs,
											FString::Printf(TEXT("(wire ...) references unknown name: %s"), *DescribeForm(Ref)),
											Node.Name, ValueForm.Line);
										return false;
									}
									FString SrcNode, SrcPin;
									Refs::SplitDottedRef(Ref.StringValue, SrcNode, SrcPin);
									OutEntry.Edges.Add(FTestDslEdge{
										SrcNode, SrcPin.IsEmpty() ? FString(TEXT("out")) : SrcPin, Node.Name, Arg.KeywordBody() });
								}
							}
							else
							{
								Node.Values.Add(FTestDslNodeValue{ Arg.KeywordBody(), FDslFormatter::FormatInline(ValueForm) });
							}
						}
						++ArgIndex;
					}
					Node.Id = EntryNodeId(OutEntry.Head, OutEntry.Name, Node.Name);
					if (CurrentGroup != INDEX_NONE)
					{
						OutEntry.Comments[CurrentGroup].Nodes.Add(Node.Name);
					}
					OutEntry.Nodes.Add(MoveTemp(Node));
				}
				else
				{
					OutError = FGraphDslError::Make(ErrorCodes::UnknownTopLevelForm, EGraphDslErrorKind::UnknownHead,
						FString::Printf(TEXT("Unknown entry body form '%s'."), Head.IsEmpty() ? TEXT("(non-list)") : *Head),
						Head, Item.Line);
					return false;
				}
			}
			return true;
		}
	};

	using FEntryTestAsset = UE::GraphDsl::TestKit::TGraphDslAssetFixture<UGraphDslTestAsset>;
}

/** Named-entry service behavior: rebuilding, created-node ID resolution,
 *  deletion, comment-box reconciliation, and positioned edit sessions. */
BEGIN_DEFINE_SPEC(FGraphDslServiceEntrySpec, "GraphDsl.Service.Entries", GraphDslTest::Flags)
	TSharedPtr<ServiceEntryTest::FEntryTestGraphDslDomain> Domain;
	TUniquePtr<FGraphDslService> Service;

	FString SeedAndRead(const FString& AssetPath, const TCHAR* Dsl)
	{
		TValueOrError<FGraphDslResult, FGraphDslError> Write = Service->Write(*Domain, AssetPath, Dsl, FString());
		if (!Write.IsValid())
		{
			AddError(FString::Printf(TEXT("seed write failed: %s"), *Write.GetError().FormatForModel()));
			return FString();
		}
		TValueOrError<FGraphDslResult, FGraphDslError> Read = Service->Read(*Domain, AssetPath, FString(), false);
		if (!Read.IsValid())
		{
			AddError(FString::Printf(TEXT("seed read failed: %s"), *Read.GetError().FormatForModel()));
			return FString();
		}
		Domain->CallLog.Reset();
		return Read.GetValue().Revision;
	}

	const FTestDslEntry* EntryNamed(const UGraphDslTestAsset* Asset, const TCHAR* Name)
	{
		const FTestDslEntry* Entry = Asset->Entries.FindByPredicate([Name](const FTestDslEntry& Candidate)
		{
			return Candidate.Name.Equals(Name, ESearchCase::CaseSensitive);
		});
		if (Entry == nullptr)
		{
			AddError(FString::Printf(TEXT("no entry named '%s'"), Name));
		}
		return Entry;
	}

	// Disambiguates two entries sharing a name under different heads.
	const FTestDslEntry* EntryNamed(const UGraphDslTestAsset* Asset, const TCHAR* Head, const TCHAR* Name)
	{
		const FTestDslEntry* Entry = Asset->Entries.FindByPredicate([Head, Name](const FTestDslEntry& Candidate)
		{
			return Candidate.Head.Equals(Head, ESearchCase::CaseSensitive)
				&& Candidate.Name.Equals(Name, ESearchCase::CaseSensitive);
		});
		if (Entry == nullptr)
		{
			AddError(FString::Printf(TEXT("no entry '%s %s'"), Head, Name));
		}
		return Entry;
	}

	FString ValueOf(const FTestDslEntry& Entry, const TCHAR* NodeName, const TCHAR* Key)
	{
		for (const FTestDslNode& Node : Entry.Nodes)
		{
			if (Node.Name.Equals(NodeName, ESearchCase::CaseSensitive))
			{
				for (const FTestDslNodeValue& Value : Node.Values)
				{
					if (Value.Key.Equals(Key, ESearchCase::CaseSensitive))
					{
						return Value.ValueText;
					}
				}
			}
		}
		return FString();
	}

	bool HasEdge(const FTestDslEntry& Entry, const TCHAR* Src, const TCHAR* Dst)
	{
		return Entry.Edges.ContainsByPredicate([Src, Dst](const FTestDslEdge& Edge)
		{
			return Edge.SrcNode.Equals(Src, ESearchCase::CaseSensitive)
				&& Edge.DstNode.Equals(Dst, ESearchCase::CaseSensitive);
		});
	}

	// Transaction rollback is unavailable when a commandlet has no editor.
	bool RequireEditor()
	{
		if (GEditor == nullptr)
		{
			AddWarning(TEXT("No GEditor; skipping (needs the editor transaction system)."));
			return false;
		}
		return true;
	}
END_DEFINE_SPEC(FGraphDslServiceEntrySpec)

void FGraphDslServiceEntrySpec::Define()
{
	BeforeEach([this]()
	{
		Service = MakeUnique<FGraphDslService>();
		Domain = MakeShared<ServiceEntryTest::FEntryTestGraphDslDomain>();
	});

	AfterEach([this]()
	{
		Service.Reset();
		Domain.Reset();
	});

	Describe(TEXT("EntryRebuild"), [this]()
	{
		// One entry carries a determining key so its edit plans as a ReLowerEntry delta.
		static constexpr const TCHAR* ModeDoc = TEXT(
			"(group A\n"
			"\t(bind x (Source :v 1 :!pos [0 0])))\n"
			"(cluster E\n"
			"\t(bind m (Source :mode a :!pos [0 0])))\n");

		It(TEXT("dispatches an entry rebuild to the domain and stays on the fast path"), [this]()
		{
			ServiceEntryTest::FEntryTestAsset Fixture(TEXT("/Temp/GraphDslEntryRebuild"));
			const FString Revision = SeedAndRead(Fixture.Path, ModeDoc);
			if (Revision.IsEmpty()) { return; }
			TValueOrError<FGraphDslResult, FGraphDslError> Result = Service->Edit(*Domain,
				Fixture.Path, { { TEXT(":mode a"), TEXT(":mode b"), false } }, Revision, FString());
			if (!TestTrue(TEXT("edit succeeded"), Result.IsValid()))
			{
				AddError(Result.GetError().FormatForModel());
				return;
			}
			TestTrue(TEXT("fast path kept"), Result.GetValue().bUsedFastPath);
			TestTrue(TEXT("the domain rebuilt the entry"), Domain->CallLog.Contains(TEXT("LowerEntry(E)")));
			TestFalse(TEXT("no document lower ran"), Domain->CallLog.Contains(TEXT("Lower")));
			TestEqual(TEXT("no warnings"), Result.GetValue().Warnings.Num(), 0);
			const FTestDslEntry* Entry = EntryNamed(Fixture.Asset, TEXT("E"));
			TestTrue(TEXT("the rebuilt entry carries the new value"),
				Entry != nullptr && ValueOf(*Entry, TEXT("m"), TEXT("mode")) == TEXT("b"));
		});

		It(TEXT("fails the edit when the entry rebuild fails"), [this]()
		{
			if (!RequireEditor()) { return; }
			ServiceEntryTest::FEntryTestAsset Fixture(TEXT("/Temp/GraphDslEntryRebuildFail"));
			const FString Revision = SeedAndRead(Fixture.Path, ModeDoc);
			if (Revision.IsEmpty()) { return; }
			Domain->LowerEntryResult = EGraphDslOpResult::Failed;
			TValueOrError<FGraphDslResult, FGraphDslError> Result = Service->Edit(*Domain,
				Fixture.Path, { { TEXT(":mode a"), TEXT(":mode b"), false } }, Revision, FString());
			TestTrue(TEXT("edit failed"), Result.HasError());
			TestTrue(TEXT("the domain's error surfaced"),
				Result.HasError() && Result.GetError().FormatForModel().Contains(TEXT("Injected LowerEntry failure.")));
			const FTestDslEntry* Entry = EntryNamed(Fixture.Asset, TEXT("E"));
			TestTrue(TEXT("the asset kept its old value"),
				Entry != nullptr && ValueOf(*Entry, TEXT("m"), TEXT("mode")) == TEXT("a"));
		});

		It(TEXT("escalates in place when the entry rebuild is not implemented"), [this]()
		{
			ServiceEntryTest::FEntryTestAsset Fixture(TEXT("/Temp/GraphDslEntryRebuildEscalate"));
			const FString Revision = SeedAndRead(Fixture.Path, ModeDoc);
			if (Revision.IsEmpty()) { return; }
			Domain->LowerEntryResult = EGraphDslOpResult::NotImplemented;
			TValueOrError<FGraphDslResult, FGraphDslError> Result = Service->Edit(*Domain,
				Fixture.Path, { { TEXT(":mode a"), TEXT(":mode b"), false } }, Revision, FString());
			if (!TestTrue(TEXT("edit succeeded"), Result.IsValid()))
			{
				AddError(Result.GetError().FormatForModel());
				return;
			}
			TestFalse(TEXT("fast path abandoned"), Result.GetValue().bUsedFastPath);
			TestTrue(TEXT("the entry rebuild was offered first"), Domain->CallLog.Contains(TEXT("LowerEntry(E)")));
			TestTrue(TEXT("the document lower ran"), Domain->CallLog.Contains(TEXT("Lower")));
			TestTrue(TEXT("the fallback names its reason"), Result.GetValue().Warnings.Num() > 0
				&& Result.GetValue().Warnings[0].Contains(TEXT("edit took the full-rebuild path"))
				&& Result.GetValue().Warnings[0].Contains(TEXT("mode")));
			const FTestDslEntry* Entry = EntryNamed(Fixture.Asset, TEXT("E"));
			TestTrue(TEXT("the rebuild applied the change"),
				Entry != nullptr && ValueOf(*Entry, TEXT("m"), TEXT("mode")) == TEXT("b"));
		});

		It(TEXT("skips the entry rebuild when the name matches entries under two heads"), [this]()
		{
			ServiceEntryTest::FEntryTestAsset Fixture(TEXT("/Temp/GraphDslEntryRebuildAmbiguous"));
			const FString Revision = SeedAndRead(Fixture.Path, TEXT(
				"(group E\n"
				"\t(bind m (Source :mode a :!pos [0 0])))\n"
				"(cluster E\n"
				"\t(bind other (Sink :!pos [0 0])))\n"));
			if (Revision.IsEmpty()) { return; }
			TValueOrError<FGraphDslResult, FGraphDslError> Result = Service->Edit(*Domain,
				Fixture.Path, { { TEXT(":mode a"), TEXT(":mode b"), false } }, Revision, FString());
			if (!TestTrue(TEXT("edit succeeded"), Result.IsValid()))
			{
				AddError(Result.GetError().FormatForModel());
				return;
			}
			TestFalse(TEXT("fast path abandoned"), Result.GetValue().bUsedFastPath);
			// An ambiguous name must never guess an entry form for the domain.
			for (const FString& Call : Domain->CallLog)
			{
				TestFalse(FString::Printf(TEXT("no entry rebuild was attempted (%s)"), *Call),
					Call.StartsWith(TEXT("LowerEntry")));
			}
			TestTrue(TEXT("the document lower ran"), Domain->CallLog.Contains(TEXT("Lower")));
			const FTestDslEntry* Entry = EntryNamed(Fixture.Asset, TEXT("E"));
			TestTrue(TEXT("the rebuild applied the change"),
				Entry != nullptr && ValueOf(*Entry, TEXT("m"), TEXT("mode")) == TEXT("b"));
		});
	});

	Describe(TEXT("CreatedIds"), [this]()
	{
		It(TEXT("resolves same-named created binds within their own entries"), [this]()
		{
			ServiceEntryTest::FEntryTestAsset Fixture(TEXT("/Temp/GraphDslEntryCreatedIds"));
			const FString Revision = SeedAndRead(Fixture.Path, TEXT(
				"(group A\n"
				"\t(bind x (Sink :!pos [0 0])))\n"
				"(group B\n"
				"\t(bind z (Sink :!pos [0 0])))\n"));
			if (Revision.IsEmpty()) { return; }
			// Both entries create a bind named n and wire it; the IDs must not cross entries.
			TValueOrError<FGraphDslResult, FGraphDslError> Result = Service->Edit(*Domain, Fixture.Path,
				{
					{ TEXT("(bind x (Sink))"), TEXT("(bind x (Sink :in n.out))\n\t(bind n (Source))"), false },
					{ TEXT("(bind z (Sink))"), TEXT("(bind z (Sink :in n.out))\n\t(bind n (Source))"), false },
				},
				Revision, FString());
			if (!TestTrue(TEXT("edit succeeded"), Result.IsValid()))
			{
				AddError(Result.GetError().FormatForModel());
				return;
			}
			TestTrue(TEXT("fast path kept"), Result.GetValue().bUsedFastPath);
			TestTrue(TEXT("entry A wired its own creation"),
				Domain->CallLog.Contains(TEXT("Connect(eid_group_A_n.out->eid_group_A_x.in in A)")));
			TestTrue(TEXT("entry B wired its own creation"),
				Domain->CallLog.Contains(TEXT("Connect(eid_group_B_n.out->eid_group_B_z.in in B)")));
			const FTestDslEntry* A = EntryNamed(Fixture.Asset, TEXT("A"));
			const FTestDslEntry* B = EntryNamed(Fixture.Asset, TEXT("B"));
			TestTrue(TEXT("entry A's edge"), A != nullptr && HasEdge(*A, TEXT("n"), TEXT("x")));
			TestTrue(TEXT("entry B's edge"), B != nullptr && HasEdge(*B, TEXT("n"), TEXT("z")));
		});

		It(TEXT("resolves same-named created binds under different heads"), [this]()
		{
			// group E and cluster E share a name; only the head tells their created binds apart.
			ServiceEntryTest::FEntryTestAsset Fixture(TEXT("/Temp/GraphDslEntryCreatedIdsHeads"));
			const FString Revision = SeedAndRead(Fixture.Path, TEXT(
				"(group E\n"
				"\t(bind x (Sink :!pos [0 0])))\n"
				"(cluster E\n"
				"\t(bind z (Sink :!pos [0 0])))\n"));
			if (Revision.IsEmpty()) { return; }
			TValueOrError<FGraphDslResult, FGraphDslError> Result = Service->Edit(*Domain, Fixture.Path,
				{
					{ TEXT("(bind x (Sink))"), TEXT("(bind x (Sink :in n.out))\n\t(bind n (Source))"), false },
					{ TEXT("(bind z (Sink))"), TEXT("(bind z (Sink :in n.out))\n\t(bind n (Source))"), false },
				},
				Revision, FString());
			if (!TestTrue(TEXT("edit succeeded"), Result.IsValid()))
			{
				AddError(Result.GetError().FormatForModel());
				return;
			}
			TestTrue(TEXT("fast path kept"), Result.GetValue().bUsedFastPath);
			TestTrue(TEXT("group E wired its own creation"),
				Domain->CallLog.Contains(TEXT("Connect(eid_group_E_n.out->eid_group_E_x.in in E)")));
			TestTrue(TEXT("cluster E wired its own creation"),
				Domain->CallLog.Contains(TEXT("Connect(eid_cluster_E_n.out->eid_cluster_E_z.in in E)")));
			const FTestDslEntry* GroupE = EntryNamed(Fixture.Asset, TEXT("group"), TEXT("E"));
			const FTestDslEntry* ClusterE = EntryNamed(Fixture.Asset, TEXT("cluster"), TEXT("E"));
			TestTrue(TEXT("group E's edge"), GroupE != nullptr && HasEdge(*GroupE, TEXT("n"), TEXT("x")));
			TestTrue(TEXT("cluster E's edge"), ClusterE != nullptr && HasEdge(*ClusterE, TEXT("n"), TEXT("z")));
		});
	});

	Describe(TEXT("Tombstones"), [this]()
	{
		It(TEXT("forces the rebuild path for a tombstoned edit and warns on a missing target"), [this]()
		{
			ServiceEntryTest::FEntryTestAsset Fixture(TEXT("/Temp/GraphDslEntryTombstone"));
			const FString Revision = SeedAndRead(Fixture.Path, TEXT(
				"(group A\n"
				"\t(bind x (Source :v 1 :!pos [0 0])))\n"
				"(group B\n"
				"\t(bind z (Sink :!pos [0 0])))\n"));
			if (Revision.IsEmpty()) { return; }
			TValueOrError<FGraphDslResult, FGraphDslError> Baseline = Service->Read(*Domain, Fixture.Path, FString(), false);
			if (!TestTrue(TEXT("baseline read"), Baseline.IsValid()))
			{
				return;
			}
			// Replace B's whole form so the tombstone carries no body.
			const FString Text = Baseline.GetValue().Dsl;
			const int32 BStart = Text.Find(TEXT("(group B"), ESearchCase::CaseSensitive);
			if (!TestTrue(TEXT("entry B found in the baseline"), BStart != INDEX_NONE))
			{
				return;
			}
			TValueOrError<FGraphDslResult, FGraphDslError> Result = Service->Edit(*Domain, Fixture.Path,
				{ { Text.Mid(BStart), TEXT("(group B :!delete)\n"), false } },
				Baseline.GetValue().Revision, FString());
			if (!TestTrue(TEXT("edit succeeded"), Result.IsValid()))
			{
				AddError(Result.GetError().FormatForModel());
				return;
			}
			TestFalse(TEXT("tombstones never take the fast path"), Result.GetValue().bUsedFastPath);
			TestTrue(TEXT("the rebuild is announced first"), Result.GetValue().Warnings.Num() > 0
				&& Result.GetValue().Warnings[0].Contains(TEXT("the document deletes entries")));
			TestTrue(TEXT("the domain deleted the entry"), Domain->CallLog.Contains(TEXT("DeleteEntry(group B)")));
			TestFalse(TEXT("entry B is gone from the text"), Result.GetValue().Dsl.Contains(TEXT("(group B")));
			TestEqual(TEXT("one entry remains"), Fixture.Asset->Entries.Num(), 1);

			// Deleting a missing entry warns and changes nothing.
			TValueOrError<FGraphDslResult, FGraphDslError> Reread = Service->Read(*Domain, Fixture.Path, FString(), false);
			if (!TestTrue(TEXT("re-read"), Reread.IsValid()))
			{
				return;
			}
			TValueOrError<FGraphDslResult, FGraphDslError> Missing = Service->Edit(*Domain, Fixture.Path,
				{ { TEXT("(group A"), TEXT("(group Zed :!delete)\n(group A"), false } },
				Reread.GetValue().Revision, FString());
			if (!TestTrue(TEXT("missing-target edit succeeded"), Missing.IsValid()))
			{
				AddError(Missing.GetError().FormatForModel());
				return;
			}
			bool bWarned = false;
			for (const FString& Warning : Missing.GetValue().Warnings)
			{
				bWarned |= Warning.Contains(TEXT("no (group) named 'Zed' to delete"));
			}
			TestTrue(TEXT("the missing target warns"), bWarned);
			TestEqual(TEXT("still one entry"), Fixture.Asset->Entries.Num(), 1);
		});
	});

	Describe(TEXT("Reconcile"), [this]()
	{
		// The boxed bind comes last because this test domain extends a comment group to the entry's end.
		static constexpr const TCHAR* BoxDoc = TEXT(
			"(group A\n"
			"\t(bind x (Source :!pos [0 0])))\n"
			"(group B\n"
			"\t; label\n"
			"\t(bind m (Source :!pos [0 0])))\n");

		It(TEXT("hands the entry's stamped binds to the domain reconcile"), [this]()
		{
			ServiceEntryTest::FEntryTestAsset Fixture(TEXT("/Temp/GraphDslEntryReconcile"));
			const FString Revision = SeedAndRead(Fixture.Path, BoxDoc);
			if (Revision.IsEmpty()) { return; }
			TValueOrError<FGraphDslResult, FGraphDslError> Result = Service->Edit(*Domain,
				Fixture.Path, { { TEXT("; label"), TEXT("; renamed"), false } }, Revision, FString());
			if (!TestTrue(TEXT("edit succeeded"), Result.IsValid()))
			{
				AddError(Result.GetError().FormatForModel());
				return;
			}
			TestTrue(TEXT("fast path kept"), Result.GetValue().bUsedFastPath);
			TestTrue(TEXT("the reconcile targeted entry B"), Domain->CallLog.Contains(TEXT("Reconcile(B)")));
			TestFalse(TEXT("no document lower ran"), Domain->CallLog.Contains(TEXT("Lower")));
			TestEqual(TEXT("the region's binds carried live ids"), Domain->LastReconcileBindIds,
				TArray<FString>{ TEXT("eid_group_B_m") });
			const FTestDslEntry* B = EntryNamed(Fixture.Asset, TEXT("B"));
			TestTrue(TEXT("the box header updated"), B != nullptr
				&& B->Comments.Num() == 1 && B->Comments[0].Text == TEXT("renamed"));
			TestTrue(TEXT("the new header reads back"), Result.GetValue().Dsl.Contains(TEXT("; renamed")));
		});

		It(TEXT("escalates or fails the edit as the domain reconcile answers"), [this]()
		{
			if (!RequireEditor()) { return; }
			ServiceEntryTest::FEntryTestAsset Fixture(TEXT("/Temp/GraphDslEntryReconcileDispatch"));
			FString Revision = SeedAndRead(Fixture.Path, BoxDoc);
			if (Revision.IsEmpty()) { return; }

			// NotImplemented falls back to a full document rebuild in the same transaction.
			Domain->ReconcileResult = EGraphDslOpResult::NotImplemented;
			TValueOrError<FGraphDslResult, FGraphDslError> Escalated = Service->Edit(*Domain,
				Fixture.Path, { { TEXT("; label"), TEXT("; renamed"), false } }, Revision, FString());
			if (!TestTrue(TEXT("escalated edit succeeded"), Escalated.IsValid()))
			{
				AddError(Escalated.GetError().FormatForModel());
				return;
			}
			TestFalse(TEXT("fast path abandoned"), Escalated.GetValue().bUsedFastPath);
			TestTrue(TEXT("the fallback names the reconcile"), Escalated.GetValue().Warnings.Num() > 0
				&& Escalated.GetValue().Warnings[0].Contains(TEXT("no granular comment-box reconcile applied")));

			// Failed rolls the whole edit back with the domain's message.
			TValueOrError<FGraphDslResult, FGraphDslError> Reread = Service->Read(*Domain, Fixture.Path, FString(), false);
			if (!TestTrue(TEXT("re-read"), Reread.IsValid()))
			{
				return;
			}
			Domain->ReconcileResult = EGraphDslOpResult::Failed;
			TValueOrError<FGraphDslResult, FGraphDslError> Failed = Service->Edit(*Domain,
				Fixture.Path, { { TEXT("; renamed"), TEXT("; boom"), false } }, Reread.GetValue().Revision, FString());
			TestTrue(TEXT("failed edit reports the failure"), Failed.HasError());
			if (Failed.HasError())
			{
				const FString Message = Failed.GetError().FormatForModel();
				TestTrue(FString::Printf(TEXT("the error names the entry (got: %s)"), *Message),
					Message.Contains(TEXT("fast-path comment-box reconcile on 'B'")));
				TestTrue(TEXT("the domain's message survives"), Message.Contains(TEXT("Injected reconcile failure.")));
			}
			const FTestDslEntry* B = EntryNamed(Fixture.Asset, TEXT("B"));
			TestTrue(TEXT("the asset kept the pre-failure header"), B != nullptr
				&& B->Comments.Num() == 1 && B->Comments[0].Text == TEXT("renamed"));
		});
	});

	Describe(TEXT("PositionedSessions"), [this]()
	{
		It(TEXT("edits positions and detects position-only external changes"), [this]()
		{
			// The flat domain covers positioned sessions; entries are not needed here.
			FGraphDslService FlatService;
			FTestGraphDslDomain FlatDomain;
			// Hash staleness compares raised text, so position drift is visible only via :!pos.
			FlatDomain.bReportNoChangeCounter = true;

			ServiceEntryTest::FEntryTestAsset Fixture(TEXT("/Temp/GraphDslPositionedSession"));
			TValueOrError<FGraphDslResult, FGraphDslError> Seeded = FlatService.Write(FlatDomain,
				Fixture.Path, TEXT("(bind A (Source :v 1 :!pos [1 2]))\n"), FString());
			if (!TestTrue(TEXT("seed write"), Seeded.IsValid()))
			{
				return;
			}

			// A positioned session accepts position edits on the fast path.
			TValueOrError<FGraphDslResult, FGraphDslError> PosRead = FlatService.Read(FlatDomain, Fixture.Path, FString(), true);
			if (!TestTrue(TEXT("positioned read"), PosRead.IsValid()))
			{
				return;
			}
			TestTrue(TEXT("positions are in the text"), PosRead.GetValue().Dsl.Contains(TEXT(":!pos [1 2]")));
			TValueOrError<FGraphDslResult, FGraphDslError> Moved = FlatService.Edit(FlatDomain,
				Fixture.Path, { { TEXT(":!pos [1 2]"), TEXT(":!pos [30 40]"), false } },
				PosRead.GetValue().Revision, FString());
			if (!TestTrue(TEXT("position edit succeeded"), Moved.IsValid()))
			{
				AddError(Moved.GetError().FormatForModel());
				return;
			}
			TestTrue(TEXT("fast path kept"), Moved.GetValue().bUsedFastPath);
			TestEqual(TEXT("the node moved"), Fixture.Asset->Nodes[0].Pos, FIntPoint(30, 40));

			// A session whose text omits positions cannot detect an external position-only change.
			TValueOrError<FGraphDslResult, FGraphDslError> Plain = FlatService.Read(FlatDomain, Fixture.Path, FString(), false);
			if (!TestTrue(TEXT("plain read"), Plain.IsValid()))
			{
				return;
			}
			Fixture.Asset->Nodes[0].Pos = FIntPoint(7, 8);
			TValueOrError<FGraphDslResult, FGraphDslError> Blind = FlatService.Edit(FlatDomain,
				Fixture.Path, { { TEXT(":v 1"), TEXT(":v 2"), false } }, Plain.GetValue().Revision, FString());
			TestTrue(TEXT("a position-less session accepts the edit"), Blind.IsValid());

			// A positioned session detects the same kind of external move as stale.
			TValueOrError<FGraphDslResult, FGraphDslError> Positioned = FlatService.Read(FlatDomain, Fixture.Path, FString(), true);
			if (!TestTrue(TEXT("second positioned read"), Positioned.IsValid()))
			{
				return;
			}
			Fixture.Asset->Nodes[0].Pos = FIntPoint(500, 600);
			TValueOrError<FGraphDslResult, FGraphDslError> Stale = FlatService.Edit(FlatDomain,
				Fixture.Path, { { TEXT(":v 2"), TEXT(":v 3"), false } }, Positioned.GetValue().Revision, FString());
			TestTrue(TEXT("the positioned session is stale"), Stale.HasError());
			TestTrue(TEXT("the error asks for a re-read"), Stale.HasError()
				&& Stale.GetError().Kind == EGraphDslErrorKind::StaleRevision);
		});
	});
}

#endif // WITH_DEV_AUTOMATION_TESTS
