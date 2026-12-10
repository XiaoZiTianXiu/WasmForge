// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GraphDslTestDomain.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "GraphDslTestAsset.h"
#include "GraphDsl/DslFormatter.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslParser.h"
#include "GraphDsl/DslRefs.h"
#include "GraphDsl/GraphDslSchemaForms.h"

namespace UE::GraphDsl
{
	namespace
	{
		const TCHAR* const TestDomainName = TEXT("TestGraph");

		// References without a pin suffix use "out" because an empty pin cannot round-trip as text.
		FString NormalizeSrcPin(const FString& Pin)
		{
			return Pin.IsEmpty() ? TEXT("out") : Pin;
		}

		// The reference text an edge spells: bare for the default pin, dotted otherwise.
		FString EdgeRefText(const FTestDslEdge& Edge)
		{
			return Edge.SrcPin == TEXT("out")
				? Edge.SrcNode
				: FString::Printf(TEXT("%s.%s"), *Edge.SrcNode, *Edge.SrcPin);
		}

		bool IsAllDigits(const FString& Text)
		{
			if (Text.IsEmpty())
			{
				return false;
			}
			for (const TCHAR Char : Text)
			{
				if (Char < TEXT('0') || Char > TEXT('9'))
				{
					return false;
				}
			}
			return true;
		}

		// Parses stored DSL text, falling back to a symbol when invalid.
		FDslForm ParseValueText(const FString& ValueText)
		{
			TValueOrError<TArray<FDslForm>, FDslParseError> Result = FDslParser::Parse(ValueText);
			if (Result.HasError())
			{
				return FDslForm::MakeSymbol(ValueText);
			}
			TArray<FDslForm> Forms = Result.StealValue();
			return Forms.Num() > 0 ? Forms[0] : FDslForm::MakeSymbol(ValueText);
		}
	}

	FTestGraphDslDomain::FTestGraphDslDomain()
	{
		Info.DomainName = FName(TestDomainName);
		Info.AssetClasses = { UGraphDslTestAsset::StaticClass() };
		// This domain accepts top-level binds only, so it declares no container heads.
		Info.Vocabulary = { TEXT("Source"), TEXT("Filter"), TEXT("Sink") };
		// Edges spell inline at their consumer, so the planner diffs (wire ...) values.
		Info.bWireValueForms = true;
		Info.AcceptedCoreMetaKeywords = { TEXT("pos"), TEXT("pinned") };
		Info.DialectDocs = TEXT("Test domain: (bind Name (Type :key value :pin ref :pin (wire ref...))) nodes with inline edges, own-line ';' comment groups as boxes.");
		Info.bDomainOwnsLayout = false;
	}

	FTestGraphDslDomain& FTestGraphDslDomain::Get()
	{
		static FTestGraphDslDomain Domain;
		return Domain;
	}

	UGraphDslTestAsset* FTestGraphDslDomain::AsAsset(UObject* Asset) const
	{
		return Cast<UGraphDslTestAsset>(Asset);
	}

	bool FTestGraphDslDomain::GranularNotImplemented(EGraphDslOpResult& OutResult) const
	{
		if (bGranularOpsNotImplemented)
		{
			OutResult = EGraphDslOpResult::NotImplemented;
			return true;
		}
		return false;
	}

	bool FTestGraphDslDomain::Raise(UObject* Asset, const FString& Scope, TArray<FDslForm>& OutForms, FGraphDslError& OutError)
	{
		CallLog.Add(TEXT("Raise"));

		UGraphDslTestAsset* TestAsset = AsAsset(Asset);
		if (TestAsset == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("Raise: asset is not a UGraphDslTestAsset."));
			return false;
		}

		// Fail once only after mutation so pre-write reads remain unaffected.
		if (bFailNextRaise && bMutatedThisBuild)
		{
			bFailNextRaise = false;
			bMutatedThisBuild = false;
			OutError = FGraphDslError::Make(FName(TEXT("test-injected")), EGraphDslErrorKind::Internal, TEXT("Injected Raise failure."));
			return false;
		}
		bMutatedThisBuild = false;

		OutForms.Reset();

		/** Emit unboxed nodes first, then each comment box as a header followed by its contiguous
		 * member run. The first box claims duplicate members; empty boxes are dropped. */
		TArray<int32> EmitOrder;
		TMap<int32, TArray<FString>> HeaderLinesByFirstNode; // node index -> the box's ';' lines
		{
			TArray<TArray<int32>> BoxMembers;
			BoxMembers.SetNum(TestAsset->Comments.Num());
			for (int32 NodeIndex = 0; NodeIndex < TestAsset->Nodes.Num(); ++NodeIndex)
			{
				const FString& Name = TestAsset->Nodes[NodeIndex].Name;
				int32 BoxIndex = INDEX_NONE;
				for (int32 CommentIndex = 0; CommentIndex < TestAsset->Comments.Num(); ++CommentIndex)
				{
					const bool bMember = TestAsset->Comments[CommentIndex].Nodes.ContainsByPredicate(
						[&Name](const FString& Member) { return Member.Equals(Name, ESearchCase::CaseSensitive); });
					if (bMember)
					{
						BoxIndex = CommentIndex;
						break;
					}
				}
				if (BoxIndex == INDEX_NONE)
				{
					EmitOrder.Add(NodeIndex);
				}
				else
				{
					BoxMembers[BoxIndex].Add(NodeIndex);
				}
			}
			for (int32 CommentIndex = 0; CommentIndex < BoxMembers.Num(); ++CommentIndex)
			{
				if (BoxMembers[CommentIndex].Num() == 0)
				{
					continue;
				}
				TArray<FString> Lines;
				TestAsset->Comments[CommentIndex].Text.ParseIntoArray(Lines, TEXT("\n"), /*bCullEmpty=*/false);
				if (Lines.Num() == 0)
				{
					Lines.Add(FString());
				}
				HeaderLinesByFirstNode.Add(BoxMembers[CommentIndex][0], MoveTemp(Lines));
				EmitOrder.Append(BoxMembers[CommentIndex]);
			}
		}

		for (const int32 NodeIndex : EmitOrder)
		{
			const FTestDslNode& Node = TestAsset->Nodes[NodeIndex];
			TArray<FDslForm> NodeItems;
			NodeItems.Add(FDslForm::MakeSymbol(Node.Type));

			/** Incoming edges emit inline on their consumer: decimal pins as positional slots,
			 * named pins as keywords in sorted order, fan-in as an ordered (wire ...) list. */
			TArray<FString> Pins;
			TMap<FString, TArray<FString>> RefsByPin;
			TArray<TPair<int32, FString>> Positionals;
			for (const FTestDslEdge& Edge : TestAsset->Edges)
			{
				if (!Edge.DstNode.Equals(Node.Name, ESearchCase::CaseSensitive))
				{
					continue;
				}
				if (IsAllDigits(Edge.DstPin))
				{
					Positionals.Emplace(FCString::Atoi(*Edge.DstPin), EdgeRefText(Edge));
					continue;
				}
				TArray<FString>& Refs = RefsByPin.FindOrAdd(Edge.DstPin);
				if (Refs.Num() == 0)
				{
					Pins.Add(Edge.DstPin);
				}
				Refs.Add(EdgeRefText(Edge));
			}
			Positionals.Sort([](const TPair<int32, FString>& A, const TPair<int32, FString>& B)
			{
				return A.Key < B.Key;
			});
			for (const TPair<int32, FString>& Positional : Positionals)
			{
				NodeItems.Add(FDslForm::MakeSymbol(Positional.Value));
			}

			for (const FTestDslNodeValue& Value : Node.Values)
			{
				NodeItems.Add(FDslForm::MakeSymbol(FString::Printf(TEXT(":%s"), *Value.Key)));
				NodeItems.Add(ParseValueText(Value.ValueText));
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

			// Exact positions are emitted for session baselines and may be stripped for display.
			Meta::AppendPos(NodeItems, Node.Pos);
			// False is the implicit default, so only an explicit pin is ever emitted.
			if (Node.bPinned)
			{
				Meta::AppendPinned(NodeItems);
			}

			FDslForm Bind = FDslForm::MakeList({
				FDslForm::MakeSymbol(TEXT("bind")),
				FDslForm::MakeSymbol(Node.Name),
				FDslForm::MakeList(MoveTemp(NodeItems)),
			});
			// Notes use the bind's trailing comment.
			if (!Node.Note.IsEmpty())
			{
				Bind.TrailingComment = Refs::EncodeNoteText(Node.Note);
			}
			// IDs remain stable across renames.
			Bind.InternalNodeId = Node.Id;
			// The first member carries the box header.
			if (const TArray<FString>* HeaderLines = HeaderLinesByFirstNode.Find(NodeIndex))
			{
				Bind.LeadingCommentLines = *HeaderLines;
			}
			OutForms.Add(MoveTemp(Bind));
		}

		return true;
	}

	bool FTestGraphDslDomain::VerifyAfterMutation(UObject* Asset, const FString& Scope, FGraphDslError& OutError)
	{
		// Count verification calls and support one-shot failure injection.
		CallLog.Add(TEXT("VerifyAfterMutation"));
		++VerifyCount;
		if (bFailNextVerify)
		{
			bFailNextVerify = false;
			OutError = FGraphDslError::Make(FName(TEXT("test-injected")), EGraphDslErrorKind::ApplyFailed, TEXT("Injected verify failure."));
			return false;
		}
		return true;
	}

	bool FTestGraphDslDomain::Lower(UObject* Asset, const FString& Scope, const TArray<FDslForm>& Forms, TArray<FString>& OutWarnings, FGraphDslError& OutError)
	{
		CallLog.Add(TEXT("Lower"));

		UGraphDslTestAsset* TestAsset = AsAsset(Asset);
		if (TestAsset == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("Lower: asset is not a UGraphDslTestAsset."));
			return false;
		}

		if (bFailNextLower)
		{
			// Mutate before failing so rollback tests require a real transaction undo.
			TestAsset->Modify();
			TestAsset->Nodes.Empty();
			bFailNextLower = false;
			OutError = FGraphDslError::Make(FName(TEXT("test-injected")), EGraphDslErrorKind::ApplyFailed, TEXT("Injected Lower failure."));
			return false;
		}

		TestAsset->Modify();

		TArray<FTestDslNode> NewNodes;
		TArray<FTestDslEdge> NewEdges;
		TArray<FTestDslComment> NewComments;

		// Collect bind names first so bare symbols can be distinguished from literal values.
		TSet<FDslName> BindNames;
		for (const FDslForm& Form : Forms)
		{
			if (Form.Head() == TEXT("bind") && Form.Items.Num() >= 2 && Form.Items[1].Kind == EDslFormKind::Symbol)
			{
				BindNames.Add(FDslName(Form.Items[1].StringValue));
			}
		}

		// A comment-box header owns the following bind run up to the next header.
		int32 CurrentGroup = INDEX_NONE;
		for (const FDslForm& Form : Forms)
		{
			if (Form.LeadingCommentLines.Num() > 0)
			{
				FTestDslComment Group;
				Group.Text = FString::Join(Form.LeadingCommentLines, TEXT("\n"));
				CurrentGroup = NewComments.Add(MoveTemp(Group));
			}
			const FString Head = Form.Head();
			if (Head == TEXT("bind"))
			{
				if (Form.Items.Num() < 3 || Form.Items[2].Kind != EDslFormKind::List)
				{
					OutError = FGraphDslError::Make(ErrorCodes::MalformedBind, EGraphDslErrorKind::BadArgs, TEXT("bind needs a name and a node form."), Form.Head(), Form.Line);
					return false;
				}
				const FDslForm& NodeForm = Form.Items[2];

				FTestDslNode Node;
				Node.Name = Form.Items[1].StringValue;
				Node.Type = NodeForm.Head();

				int32 PositionalIndex = 0;
				bool bPosSet = false;
				for (int32 Index = 1; Index < NodeForm.Items.Num(); ++Index)
				{
					const FDslForm& Item = NodeForm.Items[Index];
					if (!Item.IsKeyword())
					{
						// Positional references use their decimal argument index as the destination pin.
						if (Refs::IsPlainNodeRef(Item, BindNames))
						{
							FString SrcNode, SrcPin;
							Refs::SplitDottedRef(Item.StringValue, SrcNode, SrcPin);
							NewEdges.Add(FTestDslEdge{ SrcNode, NormalizeSrcPin(SrcPin), Node.Name, FString::FromInt(PositionalIndex) });
						}
						++PositionalIndex;
						continue;
					}
					const FDslForm* ValueForm = (Index + 1 < NodeForm.Items.Num()) ? &NodeForm.Items[Index + 1] : nullptr;
					if (ValueForm == nullptr)
					{
						continue;
					}
					const FString Key = Item.KeywordBody();
					if (Item.StringValue == Meta::PosToken)
					{
						// Use the shared position coercion so incremental edits and full rebuilds agree.
						if (!bPosSet && Refs::TryParsePosValue(*ValueForm, Node.Pos))
						{
							bPosSet = true;
						}
					}
					else if (Item.StringValue == Meta::PinnedToken)
					{
						if (ValueForm->Kind == EDslFormKind::Bool)
						{
							Node.bPinned = ValueForm->bBoolValue;
						}
					}
					else if (Item.IsMetaKeyword())
					{
						// Only position and pinned state apply; other metadata warns and is ignored.
						Meta::FDslMetaValue Unused;
						FString Issue;
						Meta::ExtractPair(Item.MetaName(), *ValueForm, Info.MetaKeywords, Info.AcceptedCoreMetaKeywords, Unused, Issue);
						OutWarnings.Add(FString::Printf(TEXT("%s: %s"), *Node.Name, *Issue));
					}
					else if (ValueForm->Kind == EDslFormKind::List
						&& ValueForm->Head().Equals(TEXT("wire"), ESearchCase::CaseSensitive))
					{
						// An explicit wire list adds one edge per source, in list order.
						if (ValueForm->Items.Num() < 2)
						{
							OutError = FGraphDslError::Make(ErrorCodes::NotADataSource, EGraphDslErrorKind::BadArgs,
								TEXT("(wire ...) needs at least one source."), Node.Name, ValueForm->Line);
							return false;
						}
						for (int32 RefIndex = 1; RefIndex < ValueForm->Items.Num(); ++RefIndex)
						{
							const FDslForm& Ref = ValueForm->Items[RefIndex];
							if (!Refs::IsPlainNodeRef(Ref, BindNames))
							{
								OutError = FGraphDslError::Make(ErrorCodes::UnknownReference, EGraphDslErrorKind::BadArgs,
									FString::Printf(TEXT("(wire ...) references unknown name: %s"), *DescribeForm(Ref)),
									Node.Name, ValueForm->Line);
								return false;
							}
							FString SrcNode, SrcPin;
							Refs::SplitDottedRef(Ref.StringValue, SrcNode, SrcPin);
							NewEdges.Add(FTestDslEdge{ SrcNode, NormalizeSrcPin(SrcPin), Node.Name, Key });
						}
					}
					else
					{
						// Bound symbols create edges; other symbols remain literal values.
						if (Refs::IsPlainNodeRef(*ValueForm, BindNames))
						{
							FString SrcNode, SrcPin;
							Refs::SplitDottedRef(ValueForm->StringValue, SrcNode, SrcPin);
							NewEdges.Add(FTestDslEdge{ SrcNode, NormalizeSrcPin(SrcPin), Node.Name, Key });
						}
						else
						{
							FTestDslNodeValue Value;
							Value.Key = Key;
							Value.ValueText = FDslFormatter::FormatInline(*ValueForm);
							Node.Values.Add(MoveTemp(Value));
						}
					}
					++Index;
				}
				// Resolve notes through the shared node-then-bind trailing-comment rule.
				Node.Note = Refs::ResolveNodeNote(&NodeForm, &Form);
				/** A complete rebuild assigns deterministic or deliberately fresh IDs; incremental renaming
				 * preserves the existing ID in either mode. */
				Node.Id = bChurnIdsOnLower
					? FString::Printf(TEXT("churned_%d"), ++ChurnCounter)
					: UGraphDslTestAsset::MakeInternalNodeId(Node.Name);
				if (CurrentGroup != INDEX_NONE)
				{
					NewComments[CurrentGroup].Nodes.Add(Node.Name);
				}
				NewNodes.Add(MoveTemp(Node));
			}
			else
			{
				OutError = FGraphDslError::Make(ErrorCodes::UnknownTopLevelForm, EGraphDslErrorKind::UnknownHead,
					FString::Printf(TEXT("Unknown top-level form '%s'."), Head.IsEmpty() ? TEXT("(non-list)") : *Head), Head, Form.Line);
				return false;
			}
		}

		// Memberless groups are dropped with a warning.
		for (int32 Index = NewComments.Num() - 1; Index >= 0; --Index)
		{
			if (NewComments[Index].Nodes.Num() == 0)
			{
				OutWarnings.Add(FString::Printf(
					TEXT("the ';' comment group \"%s\" wraps no binds, so it makes no comment box and is not preserved"),
					*NewComments[Index].Text));
				NewComments.RemoveAt(Index);
			}
		}

		TestAsset->Nodes = MoveTemp(NewNodes);
		TestAsset->Edges = MoveTemp(NewEdges);
		TestAsset->Comments = MoveTemp(NewComments);
		++TestAsset->ChangeCounter;

		// Mark successful mutation after draining injected warnings.
		OutWarnings.Append(PendingWarnings);
		PendingWarnings.Reset();
		bMutatedThisBuild = true;
		return true;
	}

	EGraphDslOpResult FTestGraphDslDomain::CreateNode(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& BindName, const FDslForm& NodeForm, FString& OutNodeId, FGraphDslError& OutError)
	{
		CallLog.Add(FString::Printf(TEXT("CreateNode(%s)"), *BindName));
		EGraphDslOpResult Result;
		if (GranularNotImplemented(Result))
		{
			return Result;
		}
		UGraphDslTestAsset* TestAsset = AsAsset(Asset);
		if (TestAsset == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("CreateNode: bad asset."));
			return EGraphDslOpResult::Failed;
		}
		TestAsset->Modify();

		// CreateNode stores literals only. References are wired later by explicit Connect operations.
		TSet<FDslName> ExistingNames;
		for (const FTestDslNode& N : TestAsset->Nodes) { ExistingNames.Add(FDslName(N.Name)); }

		// Names must remain unique because edges are keyed by node name.
		if (ExistingNames.Contains(FDslName(BindName)))
		{
			OutError = FGraphDslError::Make(ErrorCodes::DuplicateBindName, EGraphDslErrorKind::ApplyFailed,
				FString::Printf(TEXT("CreateNode: a node named '%s' already exists."), *BindName));
			return EGraphDslOpResult::Failed;
		}

		FTestDslNode Node;
		Node.Name = BindName;
		Node.Type = NodeForm.Head();
		bool bPosSet = false;
		for (int32 Index = 1; Index < NodeForm.Items.Num(); ++Index)
		{
			const FDslForm& Item = NodeForm.Items[Index];
			if (Item.IsKeyword() && Index + 1 < NodeForm.Items.Num())
			{
				const FDslForm& ValueForm = NodeForm.Items[Index + 1];
				if (Item.StringValue == Meta::PosToken)
				{
					// Match the full-rebuild path's position coercion.
					if (!bPosSet && Refs::TryParsePosValue(ValueForm, Node.Pos))
					{
						bPosSet = true;
					}
				}
				else if (Item.StringValue == Meta::PinnedToken)
				{
					if (ValueForm.Kind == EDslFormKind::Bool)
					{
						Node.bPinned = ValueForm.bBoolValue;
					}
				}
				else if (!Item.IsMetaKeyword())
				{
					// References and wire lists are wired by explicit Connect operations, never stored.
					const bool bIsReference = Refs::IsPlainNodeRef(ValueForm, ExistingNames)
						|| (ValueForm.Kind == EDslFormKind::List
							&& ValueForm.Head().Equals(TEXT("wire"), ESearchCase::CaseSensitive));
					if (!bIsReference)
					{
						FTestDslNodeValue Value;
						Value.Key = Item.KeywordBody();
						Value.ValueText = FDslFormatter::FormatInline(ValueForm);
						Node.Values.Add(MoveTemp(Value));
					}
				}
				++Index;
			}
		}
		// Create forms carry the resolved node note as their trailing comment.
		Node.Note = Refs::ResolveNodeNote(&NodeForm, &NodeForm);
		Node.Id = UGraphDslTestAsset::MakeInternalNodeId(BindName);
		OutNodeId = Node.Id;
		TestAsset->Nodes.Add(MoveTemp(Node));
		++TestAsset->ChangeCounter;
		bMutatedThisBuild = true;
		// Return the opaque ID used to resolve later connection operations.
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FTestGraphDslDomain::DeleteNode(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, FGraphDslError& OutError)
	{
		CallLog.Add(FString::Printf(TEXT("DeleteNode(%s)"), *NodeId));
		EGraphDslOpResult Result;
		if (GranularNotImplemented(Result))
		{
			return Result;
		}
		UGraphDslTestAsset* TestAsset = AsAsset(Asset);
		if (TestAsset == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("DeleteNode: bad asset."));
			return EGraphDslOpResult::Failed;
		}
		TestAsset->Modify();
		const int32 Index = TestAsset->FindNodeIndex(NodeId);
		// Stored edges use node names rather than opaque IDs.
		const FString NodeName = (Index != INDEX_NONE) ? TestAsset->Nodes[Index].Name : FString();
		if (Index != INDEX_NONE)
		{
			TestAsset->Nodes.RemoveAt(Index);
		}
		if (!NodeName.IsEmpty())
		{
			TestAsset->Edges.RemoveAll([&NodeName](const FTestDslEdge& Edge)
			{
				return Edge.SrcNode.Equals(NodeName, ESearchCase::CaseSensitive)
					|| Edge.DstNode.Equals(NodeName, ESearchCase::CaseSensitive);
			});
		}
		++TestAsset->ChangeCounter;
		bMutatedThisBuild = true;
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FTestGraphDslDomain::RenameNode(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& NewName, FString& OutNewId, FGraphDslError& OutError)
	{
		CallLog.Add(FString::Printf(TEXT("RenameNode(%s->%s)"), *NodeId, *NewName));
		EGraphDslOpResult Result;
		if (GranularNotImplemented(Result))
		{
			return Result;
		}
		UGraphDslTestAsset* TestAsset = AsAsset(Asset);
		if (TestAsset == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("RenameNode: bad asset."));
			return EGraphDslOpResult::Failed;
		}
		const int32 Index = TestAsset->FindNodeIndex(NodeId);
		if (Index == INDEX_NONE)
		{
			OutError = FGraphDslError::Make(ErrorCodes::UnknownNodeId, EGraphDslErrorKind::ApplyFailed, FString::Printf(TEXT("RenameNode: no node '%s'."), *NodeId));
			return EGraphDslOpResult::Failed;
		}
		// A duplicate node name would corrupt the name-keyed edge storage.
		for (int32 Other = 0; Other < TestAsset->Nodes.Num(); ++Other)
		{
			if (Other != Index && TestAsset->Nodes[Other].Name.Equals(NewName, ESearchCase::CaseSensitive))
			{
				OutError = FGraphDslError::Make(ErrorCodes::DuplicateBindName, EGraphDslErrorKind::ApplyFailed,
					FString::Printf(TEXT("RenameNode: a node named '%s' already exists."), *NewName));
				return EGraphDslOpResult::Failed;
			}
		}
		TestAsset->Modify();
		const FString OldName = TestAsset->Nodes[Index].Name;
		// Preserve the ID while updating name-based edges and comment membership.
		TestAsset->Nodes[Index].Name = NewName;
		for (FTestDslEdge& Edge : TestAsset->Edges)
		{
			if (Edge.SrcNode.Equals(OldName, ESearchCase::CaseSensitive)) { Edge.SrcNode = NewName; }
			if (Edge.DstNode.Equals(OldName, ESearchCase::CaseSensitive)) { Edge.DstNode = NewName; }
		}
		for (FTestDslComment& Comment : TestAsset->Comments)
		{
			for (FString& Member : Comment.Nodes)
			{
				if (Member.Equals(OldName, ESearchCase::CaseSensitive)) { Member = NewName; }
			}
		}
		++TestAsset->ChangeCounter;
		bMutatedThisBuild = true;
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FTestGraphDslDomain::Connect(UObject* Asset, const FGraphDslOpContext& Ctx, const FGraphDslEndpoint& Src, const FGraphDslEndpoint& Dst, FGraphDslError& OutError)
	{
		CallLog.Add(FString::Printf(TEXT("Connect(%s.%s->%s.%s)"), *Src.NodeId, *Src.Pin, *Dst.NodeId, *Dst.Pin));
		EGraphDslOpResult Result;
		if (GranularNotImplemented(Result))
		{
			return Result;
		}
		UGraphDslTestAsset* TestAsset = AsAsset(Asset);
		if (TestAsset == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("Connect: bad asset."));
			return EGraphDslOpResult::Failed;
		}
		// Resolve opaque endpoint IDs to the names stored by edges.
		const FString SrcName = TestAsset->FindNodeNameById(Src.NodeId);
		const FString DstName = TestAsset->FindNodeNameById(Dst.NodeId);
		if (SrcName.IsEmpty() || DstName.IsEmpty())
		{
			OutError = FGraphDslError::Make(ErrorCodes::UnknownNodeId, EGraphDslErrorKind::ApplyFailed,
				FString::Printf(TEXT("Connect: unknown node id '%s'."), SrcName.IsEmpty() ? *Src.NodeId : *Dst.NodeId));
			return EGraphDslOpResult::Failed;
		}
		/** GrowingSink is the only test node with enforced pin shape. It exercises missing pins,
		 * ordered pin growth, and rejection of an already occupied input. Other node types accept
		 * arbitrary pin names so general planner tests can remain lightweight. */
		const int32 DstIndex = TestAsset->FindNodeIndex(Dst.NodeId);
		if (TestAsset->Nodes.IsValidIndex(DstIndex) && TestAsset->Nodes[DstIndex].Type == TEXT("GrowingSink"))
		{
			int32 SlotIndex = 0;
			if (!Dst.Pin.StartsWith(TEXT("In")) || !FCString::IsNumeric(*Dst.Pin.Mid(2))
				|| (SlotIndex = FCString::Atoi(*Dst.Pin.Mid(2))) < 1 || SlotIndex > 8)
			{
				OutError = FGraphDslError::Make(ErrorCodes::UnknownPin, EGraphDslErrorKind::BadArgs,
					FString::Printf(TEXT("Connect: '%s' has no pin '%s' (GrowingSink grows In1..In8, filled in order)."), *DstName, *Dst.Pin));
				return EGraphDslOpResult::Failed;
			}
			bool bPriorSlotFilled = SlotIndex == 1;
			bool bThisSlotOccupied = false;
			const FString PriorPin = FString::Printf(TEXT("In%d"), SlotIndex - 1);
			for (const FTestDslEdge& Edge : TestAsset->Edges)
			{
				if (!Edge.DstNode.Equals(DstName, ESearchCase::CaseSensitive)) { continue; }
				bPriorSlotFilled |= Edge.DstPin.Equals(PriorPin, ESearchCase::CaseSensitive);
				bThisSlotOccupied |= Edge.DstPin.Equals(Dst.Pin, ESearchCase::CaseSensitive);
			}
			if (bThisSlotOccupied)
			{
				OutError = FGraphDslError::Make(ErrorCodes::ConnectFailed, EGraphDslErrorKind::ApplyFailed,
					FString::Printf(TEXT("Connect: '%s' pin '%s' is already connected."), *DstName, *Dst.Pin));
				return EGraphDslOpResult::Failed;
			}
			if (!bPriorSlotFilled)
			{
				OutError = FGraphDslError::Make(ErrorCodes::PinGrowFailed, EGraphDslErrorKind::ApplyFailed,
					FString::Printf(TEXT("Connect: '%s' pin '%s' cannot grow ahead of '%s'."), *DstName, *Dst.Pin, *PriorPin));
				return EGraphDslOpResult::Failed;
			}
		}
		TestAsset->Modify();
		TestAsset->Edges.Add(FTestDslEdge{ SrcName, NormalizeSrcPin(Src.Pin), DstName, Dst.Pin });
		++TestAsset->ChangeCounter;
		bMutatedThisBuild = true;
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FTestGraphDslDomain::Disconnect(UObject* Asset, const FGraphDslOpContext& Ctx, const FGraphDslEndpoint& Src, const FGraphDslEndpoint& Dst, FGraphDslError& OutError)
	{
		CallLog.Add(FString::Printf(TEXT("Disconnect(%s.%s->%s.%s)"), *Src.NodeId, *Src.Pin, *Dst.NodeId, *Dst.Pin));
		EGraphDslOpResult Result;
		if (GranularNotImplemented(Result))
		{
			return Result;
		}
		UGraphDslTestAsset* TestAsset = AsAsset(Asset);
		if (TestAsset == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("Disconnect: bad asset."));
			return EGraphDslOpResult::Failed;
		}
		// Match resolved names and normalized source pins case-sensitively.
		const FString SrcName = TestAsset->FindNodeNameById(Src.NodeId);
		const FString DstName = TestAsset->FindNodeNameById(Dst.NodeId);
		const FString SrcPin = NormalizeSrcPin(Src.Pin);
		TestAsset->Modify();
		TestAsset->Edges.RemoveAll([&SrcName, &DstName, &SrcPin, &Dst](const FTestDslEdge& Edge)
		{
			return Edge.SrcNode.Equals(SrcName, ESearchCase::CaseSensitive)
				&& Edge.SrcPin.Equals(SrcPin, ESearchCase::CaseSensitive)
				&& Edge.DstNode.Equals(DstName, ESearchCase::CaseSensitive)
				&& Edge.DstPin.Equals(Dst.Pin, ESearchCase::CaseSensitive);
		});
		++TestAsset->ChangeCounter;
		bMutatedThisBuild = true;
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FTestGraphDslDomain::SetValue(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& Key, const FDslForm& Value, FGraphDslError& OutError)
	{
		CallLog.Add(FString::Printf(TEXT("SetValue(%s.%s)"), *NodeId, *Key));
		EGraphDslOpResult Result;
		if (GranularNotImplemented(Result))
		{
			return Result;
		}
		if (bFailNextSetValue)
		{
			bFailNextSetValue = false;
			OutError = FGraphDslError::Make(FName(TEXT("test-injected")), EGraphDslErrorKind::ApplyFailed, TEXT("Injected SetValue failure."));
			return EGraphDslOpResult::Failed;
		}
		UGraphDslTestAsset* TestAsset = AsAsset(Asset);
		if (TestAsset == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("SetValue: bad asset."));
			return EGraphDslOpResult::Failed;
		}
		const int32 Index = TestAsset->FindNodeIndex(NodeId);
		if (Index == INDEX_NONE)
		{
			OutError = FGraphDslError::Make(ErrorCodes::UnknownNodeId, EGraphDslErrorKind::ApplyFailed, FString::Printf(TEXT("SetValue: no node '%s'."), *NodeId));
			return EGraphDslOpResult::Failed;
		}
		TestAsset->Modify();
		FTestDslNode& Node = TestAsset->Nodes[Index];
		const FString ValueText = FDslFormatter::FormatInline(Value);
		FTestDslNodeValue* Existing = Node.Values.FindByPredicate([&Key](const FTestDslNodeValue& V)
		{
			return V.Key.Equals(Key, ESearchCase::CaseSensitive);
		});
		if (Existing != nullptr)
		{
			Existing->ValueText = ValueText;
		}
		else
		{
			Node.Values.Add(FTestDslNodeValue{ Key, ValueText });
		}
		++TestAsset->ChangeCounter;
		bMutatedThisBuild = true;
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FTestGraphDslDomain::ClearValue(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& Key, FGraphDslError& OutError)
	{
		CallLog.Add(FString::Printf(TEXT("ClearValue(%s.%s)"), *NodeId, *Key));
		EGraphDslOpResult Result;
		if (GranularNotImplemented(Result))
		{
			return Result;
		}
		UGraphDslTestAsset* TestAsset = AsAsset(Asset);
		if (TestAsset == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("ClearValue: bad asset."));
			return EGraphDslOpResult::Failed;
		}
		const int32 Index = TestAsset->FindNodeIndex(NodeId);
		if (Index == INDEX_NONE)
		{
			OutError = FGraphDslError::Make(ErrorCodes::UnknownNodeId, EGraphDslErrorKind::ApplyFailed, FString::Printf(TEXT("ClearValue: no node '%s'."), *NodeId));
			return EGraphDslOpResult::Failed;
		}
		TestAsset->Modify();
		// Clearing a missing key succeeds so replay remains idempotent.
		TestAsset->Nodes[Index].Values.RemoveAll([&Key](const FTestDslNodeValue& V)
		{
			return V.Key.Equals(Key, ESearchCase::CaseSensitive);
		});
		++TestAsset->ChangeCounter;
		bMutatedThisBuild = true;
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FTestGraphDslDomain::SetPosition(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, int32 X, int32 Y, FGraphDslError& OutError)
	{
		CallLog.Add(FString::Printf(TEXT("SetPosition(%s)"), *NodeId));
		EGraphDslOpResult Result;
		if (GranularNotImplemented(Result))
		{
			return Result;
		}
		UGraphDslTestAsset* TestAsset = AsAsset(Asset);
		if (TestAsset == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("SetPosition: bad asset."));
			return EGraphDslOpResult::Failed;
		}
		const int32 Index = TestAsset->FindNodeIndex(NodeId);
		if (Index == INDEX_NONE)
		{
			OutError = FGraphDslError::Make(ErrorCodes::UnknownNodeId, EGraphDslErrorKind::ApplyFailed, FString::Printf(TEXT("SetPosition: no node '%s'."), *NodeId));
			return EGraphDslOpResult::Failed;
		}
		TestAsset->Modify();
		TestAsset->Nodes[Index].Pos = FIntPoint(X, Y);
		++TestAsset->ChangeCounter;
		bMutatedThisBuild = true;
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FTestGraphDslDomain::SetNote(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, const FString& Note, FGraphDslError& OutError)
	{
		CallLog.Add(FString::Printf(TEXT("SetNote(%s)"), *NodeId));
		EGraphDslOpResult Result;
		if (GranularNotImplemented(Result))
		{
			return Result;
		}
		UGraphDslTestAsset* TestAsset = AsAsset(Asset);
		if (TestAsset == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("SetNote: bad asset."));
			return EGraphDslOpResult::Failed;
		}
		const int32 Index = TestAsset->FindNodeIndex(NodeId);
		if (Index == INDEX_NONE)
		{
			OutError = FGraphDslError::Make(ErrorCodes::UnknownNodeId, EGraphDslErrorKind::ApplyFailed, FString::Printf(TEXT("SetNote: no node '%s'."), *NodeId));
			return EGraphDslOpResult::Failed;
		}
		TestAsset->Modify();
		TestAsset->Nodes[Index].Note = Note;
		++TestAsset->ChangeCounter;
		bMutatedThisBuild = true;
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FTestGraphDslDomain::SetNotePinned(UObject* Asset, const FGraphDslOpContext& Ctx, const FString& NodeId, bool bPinned, FGraphDslError& OutError)
	{
		CallLog.Add(FString::Printf(TEXT("SetNotePinned(%s)"), *NodeId));
		EGraphDslOpResult Result;
		if (GranularNotImplemented(Result))
		{
			return Result;
		}
		UGraphDslTestAsset* TestAsset = AsAsset(Asset);
		if (TestAsset == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("SetNotePinned: bad asset."));
			return EGraphDslOpResult::Failed;
		}
		const int32 Index = TestAsset->FindNodeIndex(NodeId);
		if (Index == INDEX_NONE)
		{
			OutError = FGraphDslError::Make(ErrorCodes::UnknownNodeId, EGraphDslErrorKind::ApplyFailed, FString::Printf(TEXT("SetNotePinned: no node '%s'."), *NodeId));
			return EGraphDslOpResult::Failed;
		}
		TestAsset->Modify();
		TestAsset->Nodes[Index].bPinned = bPinned;
		++TestAsset->ChangeCounter;
		bMutatedThisBuild = true;
		return EGraphDslOpResult::Succeeded;
	}

	EGraphDslOpResult FTestGraphDslDomain::ReconcileCommentBoxes(UObject* Asset, const FGraphDslOpContext& Ctx, TConstArrayView<FDslForm> Forms, FGraphDslError& OutError)
	{
		CallLog.Add(TEXT("ReconcileCommentBoxes"));
		EGraphDslOpResult Result;
		if (GranularNotImplemented(Result))
		{
			return Result;
		}
		UGraphDslTestAsset* TestAsset = AsAsset(Asset);
		if (TestAsset == nullptr)
		{
			OutError = FGraphDslError::Make(ErrorCodes::WrongAssetClass, EGraphDslErrorKind::Internal, TEXT("ReconcileCommentBoxes: bad asset."));
			return EGraphDslOpResult::Failed;
		}

		/** Rebuilds each header's following bind run after resolving stamped IDs to current names.
		 * An unresolved ID requests a complete rebuild. */
		TArray<FTestDslComment> NewComments;
		int32 CurrentGroup = INDEX_NONE;
		for (const FDslForm& Form : Forms)
		{
			if (Form.LeadingCommentLines.Num() > 0)
			{
				FTestDslComment Group;
				Group.Text = FString::Join(Form.LeadingCommentLines, TEXT("\n"));
				CurrentGroup = NewComments.Add(MoveTemp(Group));
			}
			if (Form.Head() != TEXT("bind"))
			{
				continue;
			}
			const FString LiveName = TestAsset->FindNodeNameById(Form.InternalNodeId);
			if (LiveName.IsEmpty())
			{
				return EGraphDslOpResult::NotImplemented;
			}
			if (CurrentGroup != INDEX_NONE)
			{
				NewComments[CurrentGroup].Nodes.Add(LiveName);
			}
		}
		// Memberless groups are dropped through the incremental-operation warning buffer.
		for (int32 Index = NewComments.Num() - 1; Index >= 0; --Index)
		{
			if (NewComments[Index].Nodes.Num() == 0)
			{
				PendingOpWarnings.Add(FString::Printf(
					TEXT("the ';' comment group \"%s\" wraps no binds, so it makes no comment box and is not preserved"),
					*NewComments[Index].Text));
				NewComments.RemoveAt(Index);
			}
		}

		TestAsset->Modify();
		TestAsset->Comments = MoveTemp(NewComments);
		++TestAsset->ChangeCounter;
		bMutatedThisBuild = true;
		return EGraphDslOpResult::Succeeded;
	}

	void FTestGraphDslDomain::BeginMutation(UObject* Asset, const FString& /*Scope*/)
	{
		CallLog.Add(TEXT("BeginMutation"));
	}

	void FTestGraphDslDomain::EndMutation(UObject* Asset, const FString& /*Scope*/, bool bSuccess)
	{
		CallLog.Add(FString::Printf(TEXT("EndMutation(%s)"), bSuccess ? TEXT("true") : TEXT("false")));
	}

	void FTestGraphDslDomain::TakeMutationWarnings(UObject* Asset, TArray<FString>& OutWarnings)
	{
		CallLog.Add(TEXT("TakeMutationWarnings"));
		// Drain the incremental-operation warning buffer once.
		OutWarnings.Append(PendingOpWarnings);
		PendingOpWarnings.Reset();
	}

	bool FTestGraphDslDomain::GetNodeSchema(UObject* Asset, const FString& NodeType, FGraphDslNodeSchema& OutSchema, FGraphDslError& OutError) const
	{
		/** GrowingSink has a distinct schema so tests can verify per-type schema dispatch. Its pin
		 * count is driven by connections, so Connect validates pin shape, order, and occupancy. */
		if (NodeType == TEXT("GrowingSink"))
		{
			OutSchema = Schema::MakeNodeSchema(NodeType,
				{ Schema::MakeDecl(TEXT("In1"), TEXT("any")) },
				{}, {}, {});
			return true;
		}
		// Changing "mode" changes the node shape, so the planner rebuilds the entry.
		OutSchema = Schema::MakeNodeSchema(NodeType,
			{ Schema::MakeDecl(TEXT("in"), TEXT("any")) },
			{ Schema::MakeDecl(TEXT("out"), TEXT("any")) },
			{}, { TEXT("mode") });
		return true;
	}

	uint64 FTestGraphDslDomain::GetChangeCounter(UObject* Asset) const
	{
		if (bReportNoChangeCounter)
		{
			return 0;
		}
		const UGraphDslTestAsset* TestAsset = Cast<UGraphDslTestAsset>(Asset);
		return TestAsset != nullptr ? TestAsset->ChangeCounter : 0;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS
