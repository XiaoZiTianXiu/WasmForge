// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Statement lowering, including control flow, node notes, and comment boxes.

#include "BlueprintDslLower.h"

#include "BlueprintDslGraphForms.h"
#include "BlueprintDslShared.h"
#include "EdGraph/EdGraphNode.h"
#include "GraphDsl/DslCommentHeader.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslRefs.h"
#include "K2Node_AddComponent.h"

namespace UE::GraphDsl::BlueprintDsl
{
	namespace
	{
		bool IsControlHead(const FDslForm& Head)
		{
			// The dialect's statement control heads; every other head is a node call.
			static const TSet<FDslName> Heads = {
				FDslName(TEXT("bind")), FDslName(TEXT("return")), FDslName(TEXT("if")), FDslName(TEXT("for")),
				FDslName(TEXT("while")), FDslName(TEXT("break")), FDslName(TEXT("switch")),
				FDslName(TEXT("elif")), FDslName(TEXT("else")), FDslName(TEXT("goto")), FDslName(ExitHead),
			};
			return IsSymbolForm(Head) && Heads.Contains(FDslName(Head.StringValue));
		}

		// Merge the post-branch pending exec pins from both Branch sides.
		TArray<FBlueprintDslPinRef> MergeBranchExec(const TArray<FBlueprintDslPinRef>* ThenPending,
			const TOptional<FBlueprintDslPinRef>& ThenOut, const TArray<FBlueprintDslPinRef>& ElsePending)
		{
			TArray<FBlueprintDslPinRef> Pending;
			if (ThenPending)
			{
				Pending = *ThenPending;
			}
			else if (ThenOut.IsSet())
			{
				Pending.Add(ThenOut.GetValue());
			}
			Pending.Append(ElsePending);
			return Pending;
		}

	}

	void FBlueprintDslLower::WarnDroppedComments(const FDslForm& Form, const TCHAR* Reason)
	{
		for (const FString& Line : Form.LeadingCommentLines)
		{
			Warnings.Add(FString::Printf(TEXT("comment \"; %s\" %s"), *Line, Reason));
		}
		if (!Form.TrailingComment.IsEmpty())
		{
			Warnings.Add(FString::Printf(TEXT("comment \"; %s\" %s"), *Form.TrailingComment, Reason));
		}
	}

	void FBlueprintDslLower::ExtractStmtNote(FStmtItem& Item)
	{
		/** A trailing comment annotates the statement's node. For binds, the value form's
		 *  comment wins. Control forms and node-less values cannot carry notes. */
		FDslForm& Stmt = Item.Stmt;
		if (Stmt.Items.IsEmpty())
		{
			return;
		}
		if (IsSymbolNamed(Stmt.Items[0], TEXT("bind")))
		{
			const bool bNodeValue = Stmt.Items.Num() >= 3 && IsListForm(Stmt.Items[2])
				&& !IsPinValueForm(Stmt.Items[2]) && !Stmt.Items[2].Items.IsEmpty()
				&& (IsSymbolForm(Stmt.Items[2].Items[0]) || Stmt.Items[2].Items[0].Kind == EDslFormKind::String);
			if (bNodeValue)
			{
				FDslForm& Call = Stmt.Items[2];
				if (!Call.TrailingComment.IsEmpty() && !Stmt.TrailingComment.IsEmpty())
				{
					Diags.Warn(FString::Printf(
						TEXT("(bind ...) has trailing ';' comments on both the bind and its value; the value form's is the note, \"; %s\" was dropped"),
						*Stmt.TrailingComment));
				}
				Item.Note = Refs::ResolveNodeNote(&Call, &Stmt);
				Call.TrailingComment.Reset();
				Stmt.TrailingComment.Reset();
				return;
			}
			if (!Stmt.TrailingComment.IsEmpty()
				|| (Stmt.Items.Num() >= 3 && !Stmt.Items[2].TrailingComment.IsEmpty()))
			{
				Fail(ErrorCodes::TrailingNoteInvalid, EGraphDslErrorKind::BadArgs,
					TEXT("A trailing ; note on a (bind ...) requires a node-creating value (a call or sugar form)"));
			}
			return;
		}
		if (IsControlHead(Stmt.Items[0]))
		{
			if (!Stmt.TrailingComment.IsEmpty())
			{
				Fail(ErrorCodes::TrailingNoteInvalid, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("A trailing ; note can only annotate a node-call statement, not (%s ...)"), *Stmt.Items[0].StringValue));
			}
			return;
		}
		Item.Note = Refs::ResolveNodeNote(&Stmt, nullptr);
		Stmt.TrailingComment.Reset();
	}

	TArray<FBlueprintDslLower::FStmtItem> FBlueprintDslLower::PrepareStmtItems(const TArray<FDslForm>& Stmts)
	{
		// The parser attaches each own-line comment group to the following statement.
		TArray<FStmtItem> Result;
		for (int32 SourceIndex = 0; SourceIndex < Stmts.Num(); ++SourceIndex)
		{
			const FDslForm& Item = Stmts[SourceIndex];
			if (!Item.LeadingCommentLines.IsEmpty())
			{
				// Split pooled groups when semicolon depth changes so nesting remains explicit.
				for (FDslCommentHeader& Segment : MakeCommentHeaders(Item.LeadingCommentLines, Item.Line))
				{
					FStmtItem Header;
					Header.bHeader = true;
					Header.Header = MoveTemp(Segment);
					Result.Add(MoveTemp(Header));
				}
				// Only the last header sits directly over the statement.
				Result.Last().bOverEmpty = IsSymbolNamed(Item, TEXT("_"));
			}
			if (IsSymbolNamed(Item, TEXT("_")))
			{
				// '_' preserves an empty branch or loop body and cannot carry a note.
				if (!Item.TrailingComment.IsEmpty())
				{
					Diags.Warn(FString::Printf(
						TEXT("comment \"; %s\" is attached to the empty-body placeholder '_' and was dropped"),
						*Item.TrailingComment));
				}
				continue;
			}
			if (!IsListLike(Item))
			{
				Fail(ErrorCodes::StatementNotList, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("Statement must be a list, got: %s"), *DescribeForm(Item)));
				return Result;
			}
			FStmtItem StmtItem;
			StmtItem.SourceIndex = SourceIndex;
			StmtItem.Stmt = Item;
			ExtractStmtNote(StmtItem);
			if (bFailed)
			{
				return Result;
			}
			// Remaining attachments inside a statement are unsupported.
			StmtItem.Stmt.LeadingCommentLines.Reset();
			StmtItem.Stmt.TrailingComment.Reset();
			Result.Add(MoveTemp(StmtItem));
		}
		return Result;
	}

	TSet<UEdGraphNode*> FBlueprintDslLower::OwnedAnchors()
	{
		TSet<UEdGraphNode*> Owned = SeveredAnchors.Union(AdoptedNodes);
		for (UEdGraphNode* Node : ClaimedAnchors)
		{
			if (NodeClassIs(OpNodeInfo(Node).NodeClass, *UK2Node_AddComponent::StaticClass()))
			{
				Owned.Add(Node);
			}
		}
		return Owned;
	}

	void FBlueprintDslLower::FinishCommentBox(const FString& Label, const TOptional<FLinearColor>& Color, int32 FontSize,
		const TSet<FString>& PrePaths, const TSet<UEdGraphNode*>& PreOwned)
	{
		if (!Setup.bWithCommentBoxes)
		{
			return;
		}
		const TSet<UEdGraphNode*> Owned = OwnedAnchors().Difference(PreOwned);
		TArray<UEdGraphNode*> NewNodes;
		for (UEdGraphNode* Node : OpGetNodes())
		{
			if (!PrePaths.Contains(Node->GetPathName()) || Owned.Contains(Node))
			{
				NewNodes.Add(Node);
			}
		}
		if (NewNodes.IsEmpty())
		{
			Diags.Warn(FString::Printf(TEXT("comment box \"%s\" wraps no node of its own and was dropped"), *Label));
			return;
		}
		UEdGraphNode* Box = OpAddCommentBox(Label, NewNodes);
		if (bFailed || !Box)
		{
			return;
		}
		if (Color.IsSet())
		{
			OpSetCommentColor(Box, Color.GetValue());
		}
		if (FontSize != DefaultCommentFontSize)
		{
			OpSetCommentFontSize(Box, FontSize);
		}
	}

	void FBlueprintDslLower::CreateFreeCommentBox(const FDslCommentHeader& Header)
	{
		if (!Setup.bWithCommentBoxes || !CurrentEntryNode)
		{
			return;
		}
		// A header that restates a box the entry already holds keeps that box, with its identity and place.
		const TArray<FString> Wanted = BuildCommentHeaderLines(Header.Text, Header.bHasTag ? Header.Color : BpDefaultCommentColor,
			Header.FontSize, BpDefaultCommentColor, /*Depth*/ 1);
		for (UEdGraphNode* Held : HeldFreeBoxes.FindRef(CurrentEntryNode))
		{
			const FBlueprintDslCommentInfo Info = Setup.Ops->GetCommentInfo(Held);
			if (!ReusedFreeBoxes.Contains(Held) && Info.bSuccess
				&& BuildCommentHeaderLines(Info.Text, Info.Color, Info.FontSize, BpDefaultCommentColor, /*Depth*/ 1) == Wanted)
			{
				ReusedFreeBoxes.Add(Held);
				return;
			}
		}
		/** The caller moves it beside its entry once the layout has run. Until then it sits far left of every node,
		 *  so the layout cannot take a node inside its rectangle for a member. */
		int32 Left = CurrentEntryNode->NodePosX;
		for (const UEdGraphNode* Node : OpGetNodes())
		{
			Left = FMath::Min(Left, Node->NodePosX);
		}
		const FBlueprintDslNodeResult Result = Setup.Ops->AddFreeCommentBox(Setup.Graph, Header.Text,
			FIntPoint(Left - FreeCommentBoxParkingOffset, CurrentEntryNode->NodePosY));
		if (!Result.bSuccess || !Result.Node)
		{
			Fail(ErrorCodes::CommentBoxFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
			return;
		}
		if (Header.bHasTag)
		{
			OpSetCommentColor(Result.Node, Header.Color);
		}
		if (Header.FontSize != DefaultCommentFontSize)
		{
			OpSetCommentFontSize(Result.Node, Header.FontSize);
		}
		FreeBoxes.Emplace(Result.Node, CurrentEntryNode);
	}

	TArray<UEdGraphNode*> FBlueprintDslLower::StatementBodyEntries()
	{
		return FreeCommentBoxEntries(*Setup.Ops, Setup.Graph);
	}

	TArray<UEdGraphNode*> FBlueprintDslLower::FreeCommentBoxesOf(const UEdGraphNode* Entry)
	{
		TArray<UEdGraphNode*> Boxes;
		const TArray<UEdGraphNode*> Nodes = OpGetNodes();
		const TArray<UEdGraphNode*> Entries = StatementBodyEntries();
		for (UEdGraphNode* Box : OpListCommentBoxes())
		{
			if (IsFreeCommentBox(Box, Nodes) && FreeCommentBoxEntry(Box, Entries) == Entry)
			{
				Boxes.Add(Box);
			}
		}
		return Boxes;
	}

	void FBlueprintDslLower::ProcessStmts(const TArray<FDslForm>& Stmts, FBindings& Bindings, FLowerCtx& Ctx)
	{
		TArray<FStmtItem> ItemList = PrepareStmtItems(Stmts);
		if (bFailed)
		{
			return;
		}
		// Only the entry body's own statements take claims; a nested body lowers within its statement's.
		const bool bClaimsApply = bCurrentBodyClaims && StmtDepth == 0;
		const bool bTakesFreeBoxes = bCurrentBodyTakesFreeBoxes && StmtDepth == 0;
		const bool bEntryBody = StmtDepth == 0;
		TGuardValue<int32> Depth(StmtDepth, StmtDepth + 1);
		/** A depth-N header closes groups at depth N or deeper, including groups opened outside
		 *  the body it sits in. Creating inner boxes first registers each child box as a member
		 *  of its parent. The end of a statement list closes only the groups it opened. */
		const int32 Floor = OpenGroups.Num();
		auto OpenGroup = [this](const FStmtItem& Item)
		{
			FOpenGroup Group;
			Group.Header = Item.Header;
			for (UEdGraphNode* Node : OpGetNodes())
			{
				Group.PrePaths.Add(Node->GetPathName());
			}
			Group.PreOwned = OwnedAnchors();
			OpenGroups.Add(MoveTemp(Group));
		};

		auto CloseGroups = [this](int32 Depth, int32 KeepCount)
		{
			while (OpenGroups.Num() > KeepCount && OpenGroups.Last().Header.Depth >= Depth)
			{
				const FOpenGroup Group = OpenGroups.Pop();
				// Untagged boxes keep the editor default, which is not white.
				FinishCommentBox(Group.Header.Text,
					Group.Header.bHasTag ? TOptional<FLinearColor>(Group.Header.Color) : TOptional<FLinearColor>(),
					Group.Header.FontSize, Group.PrePaths, Group.PreOwned);
				if (bFailed)
				{
					return;
				}
			}
		};

		for (int32 ItemIndex = 0; ItemIndex < ItemList.Num(); ++ItemIndex)
		{
			const FStmtItem& Item = ItemList[ItemIndex];
			if (Item.bHeader)
			{
				CloseGroups(Item.Header.Depth, 0);
				if (bFailed)
				{
					// Do not attribute a failed group close to the following statement.
					return;
				}
				// A one-semicolon header over _ wraps no statement run: it is a box of its own.
				if (Item.bOverEmpty && bTakesFreeBoxes && Item.Header.Depth == 1)
				{
					CreateFreeCommentBox(Item.Header);
					if (bFailed)
					{
						return;
					}
					continue;
				}
				OpenGroup(Item);
				continue;
			}

			const FDslForm& Stmt = Item.Stmt;
			TGuardValue<const TArray<UEdGraphNode*>*> Claims(ActiveClaims,
				bClaimsApply ? Setup.StatementClaims->Find(CurrentBodyStart + Item.SourceIndex) : ActiveClaims);
			// Only bind and call statements survive note validation.
			const FString* StmtNote = Item.Note.IsEmpty() ? nullptr : &Item.Note;
			const bool bExecBefore = !Ctx.PendingExec.IsEmpty();
			const FDslForm& Head = Stmt.Items.IsEmpty() ? Stmt : Stmt.Items[0];
			// Ahead of the control-flow heads, so (if :!delete) is refused instead of lowering as a branch with no condition.
			if (IsAnchorDeleteForm(Stmt))
			{
				if (bEntryBody)
				{
					ProcessAnchorDelete(Stmt, StmtNote);
				}
				else if (CheckAnchorDeleteHead(Stmt))
				{
					RefuseNestedAnchorDelete(Stmt);
				}
			}
			else if (IsSymbolNamed(Head, TEXT("bind")))
			{
				ProcessBind(Stmt, Bindings, Ctx, StmtNote);
			}
			else if (IsSymbolNamed(Head, TEXT("return")))
			{
				ProcessReturn(Stmt, Bindings, Ctx);
			}
			else if (IsSymbolNamed(Head, ExitHead))
			{
				ProcessExit(Stmt, Bindings, Ctx);
			}
			else if (IsSymbolNamed(Head, TEXT("if")))
			{
				ProcessIf(StripStmtMeta(Stmt), Bindings, Ctx);
			}
			else if (IsSymbolNamed(Head, TEXT("for")))
			{
				ProcessFor(StripStmtMeta(Stmt), Bindings, Ctx);
			}
			else if (IsSymbolNamed(Head, TEXT("while")))
			{
				ProcessWhile(StripStmtMeta(Stmt), Bindings, Ctx);
			}
			else if (IsSymbolNamed(Head, TEXT("break")))
			{
				// The struct verb shares the symbol; only the bare form is the loop break.
				if (Stmt.Items.Num() > 1)
				{
					Fail(ErrorCodes::BreakOutsideLoop, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("(break) takes no arguments; the struct verb (break `Struct` value) is an expression and belongs in a bind or argument position: %s"),
						*DescribeForm(Stmt)));
				}
				else if (Ctx.bInWhile)
				{
					Fail(ErrorCodes::BreakInWhile, EGraphDslErrorKind::BadArgs,
						TEXT("(break) cannot exit a (while) loop - the While Loop macro has no Break input. To stop the loop, clear a flag variable its condition reads."));
				}
				else if (!Ctx.BreakPin.IsSet())
				{
					Fail(ErrorCodes::BreakOutsideLoop, EGraphDslErrorKind::BadArgs, TEXT("(break) used outside a breakable loop"));
				}
				else
				{
					for (const FBlueprintDslPinRef& Pin : Ctx.PendingExec)
					{
						OpConnect(Pin, Ctx.BreakPin.GetValue());
					}
					Ctx.PendingExec.Reset();
				}
			}
			else if (IsSymbolNamed(Head, TEXT("switch")))
			{
				ProcessSwitch(StripStmtMeta(Stmt), Bindings, Ctx);
			}
			else if (IsSymbolNamed(Head, TEXT("goto")))
			{
				ProcessGoto(StripStmtMeta(Stmt), Ctx);
			}
			else if (IsSymbolNamed(Head, TEXT("elif")) || IsSymbolNamed(Head, TEXT("else")))
			{
				Fail(ErrorCodes::ElseNotLast, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(%s) must be the last form inside an (if) or (elif) body - it is the else branch, not a statement after it"),
					*Head.StringValue));
			}
			else
			{
				EvalNodeCall(Stmt, Bindings, Ctx, StmtNote);
			}
			if (!bFailed && (!PendingStmtLabel.IsEmpty() || !PendingStmtVia.IsEmpty()))
			{
				// Every control handler consumes the strip; anything left is a bug.
				Fail(ErrorCodes::InternalInvariant, EGraphDslErrorKind::Internal,
					TEXT("A stripped ':!label' or ':!via' was never applied to its statement - lower bookkeeping bug"));
			}
			if (bFailed)
			{
				// Stop before closing groups after a statement failure.
				WrapStmtContext(Stmt);
				return;
			}

			if (bExecBefore && Ctx.PendingExec.IsEmpty())
			{
				const FStmtItem* Next = nullptr;
				for (int32 NextIndex = ItemIndex + 1; NextIndex < ItemList.Num(); ++NextIndex)
				{
					if (!ItemList[NextIndex].bHeader)
					{
						Next = &ItemList[NextIndex];
						break;
					}
				}
				if (Next)
				{
					// Group-close failures have no local statement context.
					Fail(ErrorCodes::UnreachableCode, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("Unreachable code after branch/return: %s"), *DescribeForm(Next->Stmt)));
					return;
				}
				break;
			}
		}

		CloseGroups(1, Floor);
	}

	FDslForm FBlueprintDslLower::StripStmtMeta(const FDslForm& Form)
	{
		/** Control statements carry ':!label' and ':!via' in their own form (call statements
		 *  carry them on the call form, where CreateCallNode and ApplyMetaArgs consume them).
		 *  Strip them here so the handlers' positional parsing never sees the pairs. */
		FDslForm Stripped = Form;
		for (int32 Index = 0; Index + 1 < Stripped.Items.Num(); ++Index)
		{
			if (!Stripped.Items[Index].IsMetaKeyword())
			{
				continue;
			}
			// Metadata names match without case, like FindMetaKeyword.
			const FString MetaName = Stripped.Items[Index].MetaName();
			const bool bLabel = MetaName.Equals(TEXT("label"), ESearchCase::IgnoreCase);
			if (!bLabel && !MetaName.Equals(TEXT("via"), ESearchCase::IgnoreCase))
			{
				continue;
			}
			const TCHAR* Token = bLabel ? Meta::LabelToken : Meta::ViaToken;
			FString& Pending = bLabel ? PendingStmtLabel : PendingStmtVia;
			FString Name;
			if (!Forms::TryNameText(Stripped.Items[Index + 1], Name))
			{
				Fail(ErrorCodes::MalformedMeta, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("%s expects a name, got: %s"), Token, *DescribeForm(Stripped.Items[Index + 1])), Form.Line);
				return Stripped;
			}
			if (!Pending.IsEmpty())
			{
				Fail(ErrorCodes::MalformedMeta, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("a statement carries more than one '%s'"), Token), Form.Line);
				return Stripped;
			}
			Pending = MoveTemp(Name);
			PendingStmtLabelLine = Form.Line;
			Stripped.Items.RemoveAt(Index, 2);
			--Index;
		}
		return Stripped;
	}

	void FBlueprintDslLower::ProcessGoto(const FDslForm& Form, FLowerCtx& Ctx)
	{
		// (goto Label [:!via `Pin`]): wiring waits until the labeled statement exists.
		if (Form.Items.Num() != 2 || !PendingStmtLabel.IsEmpty())
		{
			Fail(ErrorCodes::MalformedGoto, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(goto) takes a label, with %s `Pin` to enter a non-default exec input: (goto _label %s `Reset`)"),
				Meta::ViaToken, Meta::ViaToken), Form.Line);
			PendingStmtLabel.Reset();
			return;
		}
		FPendingGotoWire Wire;
		if (!Forms::TryNameText(Form.Items[1], Wire.Label))
		{
			Fail(ErrorCodes::MalformedGoto, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(goto) label must be a name, got: %s"), *DescribeForm(Form.Items[1])), Form.Line);
			return;
		}
		Wire.PinName = ConsumeStmtMeta(nullptr);
		Wire.Line = Form.Line;
		// Record pin names now: later statements may reshape a source's pin indices.
		for (const FBlueprintDslPinRef& Pin : Ctx.PendingExec)
		{
			FPendingGotoWire::FSrc Src;
			Src.Node = ToRawPtr(Pin.Node);
			const FBlueprintDslNodeInfo Info = OpNodeInfo(Src.Node);
			if (bFailed)
			{
				return;
			}
			if (Pin.Direction != EGPD_Output || !Info.OutputPins.IsValidIndex(Pin.IndexId))
			{
				Fail(ErrorCodes::InternalInvariant, EGraphDslErrorKind::Internal,
					TEXT("(goto) found a pending exec source without a resolvable output pin - lower bookkeeping bug"), Form.Line);
				return;
			}
			Src.PinName = Info.OutputPins[Pin.IndexId].Name;
			Wire.Sources.Add(MoveTemp(Src));
		}
		// Like (return), a goto ends this chain; following statements are unreachable.
		Ctx.PendingExec.Reset();
		PendingGotoWires.Add(MoveTemp(Wire));
	}

	bool FBlueprintDslLower::ParseBindTargets(const FDslForm& Target, TArray<FString>& OutNames, TArray<FString>& OutMembers)
	{
		OutNames.Reset();
		OutMembers.Reset();
		if (!IsListLike(Target))
		{
			FString Name;
			if (!Forms::TryNameText(Target, Name))
			{
				// Bind targets must be names (Symbol or quoted String).
				Fail(ErrorCodes::InvalidBindName, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(bind) target must be a name, got: %s"), *DescribeForm(Target)));
				return false;
			}
			OutNames.Add(MoveTemp(Name));
			return true;
		}
		for (int32 Index = 0; Index < Target.Items.Num(); ++Index)
		{
			const FDslForm& Item = Target.Items[Index];
			if (IsListLike(Item))
			{
				/** A (Member name) pair says which member an output reads, for nodes that hide some
				 * of the members they could show. Mixing pairs with bare names would leave the
				 * positional slots ambiguous, so a target uses one form throughout. */
				if (OutNames.Num() != OutMembers.Num())
				{
					Fail(ErrorCodes::InvalidBindName, EGraphDslErrorKind::BadArgs,
						TEXT("(bind) target mixes positional names with (Member name) pairs; use one form throughout"));
					return false;
				}
				FString Member;
				FString Name;
				if (Item.Items.Num() != 2
					|| !Forms::TryNameText(Item.Items[0], Member)
					|| !Forms::TryNameText(Item.Items[1], Name))
				{
					Fail(ErrorCodes::InvalidBindName, EGraphDslErrorKind::BadArgs, FString::Printf(
						TEXT("(bind) member target must be a (Member name) pair, got: %s"), *DescribeForm(Item)));
					return false;
				}
				OutMembers.Add(MoveTemp(Member));
				OutNames.Add(MoveTemp(Name));
				continue;
			}
			FString Name;
			if (!Forms::TryNameText(Item, Name))
			{
				Fail(ErrorCodes::InvalidBindName, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(bind) targets must be names, got: %s"), *DescribeForm(Item)));
				return false;
			}
			if (!OutMembers.IsEmpty())
			{
				Fail(ErrorCodes::InvalidBindName, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(bind) target mixes (Member name) pairs with the positional name '%s'; use one form throughout"),
					*Name));
				return false;
			}
			OutNames.Add(MoveTemp(Name));
		}
		return true;
	}

	FBlueprintDslNodeInfo FBlueprintDslLower::ApplyBoundMembers(const FBlueprintDslNodeInfo& Info, const TArray<FString>& Members)
	{
		if (Members.IsEmpty() || !Info.Node)
		{
			return Info;
		}
		const TArray<FString> Available = OpOptionalPinNames(Info.Node);
		if (bFailed)
		{
			return Info;
		}
		if (Available.IsEmpty())
		{
			FailSchema(ErrorCodes::UnknownPin, FString::Printf(
				TEXT("(bind) names members (:%s ...) but this node's pins are not member-driven; use positional names"),
				*Members[0]), Info);
			return Info;
		}
		for (const FString& Member : Members)
		{
			if (!Available.ContainsByPredicate([&Member](const FString& Candidate)
				{ return Candidate.Equals(Member, ESearchCase::IgnoreCase); }))
			{
				FailSchema(ErrorCodes::UnknownPin, FString::Printf(
					TEXT("(bind) names member \"%s\", which this node does not have. Available: %s"),
					*Member, *NameListText(Available)), Info);
				return Info;
			}
		}
		// Show exactly what the text names; anything else would add pins the document never mentions.
		for (const FString& Member : Available)
		{
			const bool bShown = Members.ContainsByPredicate([&Member](const FString& Named)
				{ return Named.Equals(Member, ESearchCase::IgnoreCase); });
			OpSetOptionalPinShown(Info.Node, Member, bShown);
			if (bFailed)
			{
				return Info;
			}
		}
		return OpNodeInfo(Info.Node);
	}

	void FBlueprintDslLower::BindTargetsByMember(const FBlueprintDslNodeInfo& Info, const TArray<FString>& Names,
		const TArray<FString>& Members, FBindings& Bindings)
	{
		const TArray<const FBlueprintDslPinInfo*> Outs = DataOuts(Info);
		for (int32 Index = 0; Index < Names.Num() && Index < Members.Num(); ++Index)
		{
			const FString& Member = Members[Index];
			const FBlueprintDslPinInfo* const* Found = Outs.FindByPredicate(
				[&Member](const FBlueprintDslPinInfo* Pin)
				{ return Pin->Name.Equals(Member, ESearchCase::IgnoreCase); });
			if (!Found)
			{
				TArray<FString> Available;
				for (const FBlueprintDslPinInfo* Pin : Outs)
				{
					Available.Add(Pin->Name);
				}
				FailSchema(ErrorCodes::UnknownPin, FString::Printf(
					TEXT("(bind) names member \"%s\", which the node shows no output pin for. Available: %s"),
					*Member, *NameListText(Available)), Info);
				return;
			}
			RegisterBinding(Bindings, Names[Index], (*Found)->PinId);
		}
	}

	void FBlueprintDslLower::ProcessBind(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx, const FString* StmtNote)
	{
		if (Form.Items.Num() < 3)
		{
			Fail(ErrorCodes::MalformedBind, EGraphDslErrorKind::BadArgs, TEXT("(bind) requires a target and an expression"));
			return;
		}
		const FDslForm& Target = Form.Items[1];
		const FDslForm& ValExpr = Form.Items[2];

		// Continuation binds may name one output or positionally name several outputs.
		if (Form.Items.Num() > 3)
		{
			TArray<const FDslForm*> NonCont;
			for (int32 ExtraIndex = 3; ExtraIndex < Form.Items.Num(); ++ExtraIndex)
			{
				if (!IsExecContForm(Form.Items[ExtraIndex]))
				{
					NonCont.Add(&Form.Items[ExtraIndex]);
				}
			}
			if (!NonCont.IsEmpty())
			{
				TArray<FString> Rendered;
				for (const FDslForm* Extra : NonCont)
				{
					Rendered.Add(DescribeForm(*Extra));
				}
				Fail(ErrorCodes::MalformedBind, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(bind) expects only exec continuations after the expression, got: %s"), *NameListText(Rendered)));
				return;
			}
			TArray<FString> TargetNames;
			TArray<FString> TargetMembers;
			if (!ParseBindTargets(Target, TargetNames, TargetMembers))
			{
				return;
			}
			TArray<FString> Already;
			for (const FString& Name : TargetNames)
			{
				if (Bindings.Contains(FDslName(Name)))
				{
					Already.Add(Name);
				}
			}
			if (!Already.IsEmpty())
			{
				// Apply the same immutability rule as ordinary binds.
				Fail(ErrorCodes::DuplicateBindName, EGraphDslErrorKind::BadArgs, TargetNames.Num() == 1
					? FString::Printf(
						TEXT("(bind) cannot rebind '%s' - it is already bound. Bindings are immutable aliases. Use a different variable name, or use Blueprint local variables for mutable state."),
						*Already[0])
					: FString::Printf(
						TEXT("(bind) cannot rebind already-bound name(s): %s. Bindings are immutable aliases - use a different variable name."),
						*NameListText(Already)));
				return;
			}
			if (!IsListLike(ValExpr))
			{
				Fail(ErrorCodes::BindNeedsNodeCall, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(bind %s ...) with exec continuations requires a node call, got: %s"), *TargetNames[0], *DescribeForm(ValExpr)));
				return;
			}
			FDslForm CombinedForm = ValExpr;
			for (int32 ExtraIndex = 3; ExtraIndex < Form.Items.Num(); ++ExtraIndex)
			{
				CombinedForm.Items.Add(Form.Items[ExtraIndex]);
			}
			/** Continuation bindings are seeded by position before member pins can be reshaped.
			 *  Member-qualified targets here could bind the body to the wrong outputs or drop links. */
			if (!TargetMembers.IsEmpty())
			{
				Fail(ErrorCodes::MalformedBind, EGraphDslErrorKind::BadArgs,
					TEXT("(bind) cannot name members on a bind that carries exec continuations; bind the node positionally, or read the members in a later statement"));
				return;
			}
			const FBlueprintDslNodeInfo ContInfo = CreateCallNode(CombinedForm, Bindings, Ctx, &TargetNames, StmtNote);
			if (bFailed)
			{
				return;
			}
			const FBlueprintDslNodeInfo ShapedInfo = ApplyBoundMembers(ContInfo, TargetMembers);
			if (bFailed)
			{
				return;
			}
			if (!TargetMembers.IsEmpty())
			{
				BindTargetsByMember(ShapedInfo, TargetNames, TargetMembers, Bindings);
				return;
			}
			const TArray<const FBlueprintDslPinInfo*> ContOuts = DataOuts(ShapedInfo);
			if (TargetNames.Num() > 1 && TargetNames.Num() > ContOuts.Num())
			{
				TArray<FString> Names;
				for (const FBlueprintDslPinInfo* Pin : ContOuts)
				{
					Names.Add(Pin->Name);
				}
				FailSchema(ErrorCodes::MultiBindCountMismatch, FString::Printf(
					TEXT("Multi-output bind has %d target(s) but node has %d data output pin(s). Available: %s"),
					TargetNames.Num(), ContOuts.Num(), *NameListText(Names)), ShapedInfo);
				return;
			}
			/** Explicit targets remain in scope after the continuations; generated output names do not.
			 *  A single target on a node without data outputs is still accepted. */
			for (int32 TargetIndex = 0; TargetIndex < TargetNames.Num() && TargetIndex < ContOuts.Num(); ++TargetIndex)
			{
				RegisterBinding(Bindings, TargetNames[TargetIndex], ContOuts[TargetIndex]->PinId);
			}
			return;
		}

		if (IsListLike(Target))
		{
			if (!IsListLike(ValExpr))
			{
				Fail(ErrorCodes::BindNeedsNodeCall, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("Multi-output bind requires a node call, got: %s"), *DescribeForm(ValExpr)));
				return;
			}
			TArray<FString> Already;
			TArray<FString> TargetNameList;
			TArray<FString> TargetMemberList;
			if (!ParseBindTargets(Target, TargetNameList, TargetMemberList))
			{
				return;
			}
			for (const FString& LhsName : TargetNameList)
			{
				if (Bindings.Contains(FDslName(LhsName)))
				{
					Already.Add(LhsName);
				}
			}
			if (!Already.IsEmpty())
			{
				Fail(ErrorCodes::DuplicateBindName, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(bind) cannot rebind already-bound name(s): %s. Bindings are immutable aliases - use a different variable name."),
					*NameListText(Already)));
				return;
			}
			// Bind arity lets a cast select its final purity before execution wiring.
			const FBlueprintDslNodeInfo Info = CreateCallNode(ValExpr, Bindings, Ctx, &TargetNameList, StmtNote);
			if (bFailed)
			{
				return;
			}
			const FBlueprintDslNodeInfo ShapedInfo = ApplyBoundMembers(Info, TargetMemberList);
			if (bFailed)
			{
				return;
			}
			if (!TargetMemberList.IsEmpty())
			{
				BindTargetsByMember(ShapedInfo, TargetNameList, TargetMemberList, Bindings);
				return;
			}
			const TArray<const FBlueprintDslPinInfo*> Outs = DataOuts(ShapedInfo);
			if (TargetNameList.Num() > Outs.Num())
			{
				TArray<FString> Names;
				for (const FBlueprintDslPinInfo* Pin : Outs)
				{
					Names.Add(Pin->Name);
				}
				FailSchema(ErrorCodes::MultiBindCountMismatch, FString::Printf(
					TEXT("Multi-output bind has %d target(s) but node has %d data output pin(s). Available: %s"),
					TargetNameList.Num(), Outs.Num(), *NameListText(Names)), ShapedInfo);
				return;
			}
			for (int32 TargetIndex = 0; TargetIndex < TargetNameList.Num(); ++TargetIndex)
			{
				RegisterBinding(Bindings, TargetNameList[TargetIndex], Outs[TargetIndex]->PinId);
			}
		}
		else
		{
			FString Name;
			if (!Forms::TryNameText(Target, Name))
			{
				Fail(ErrorCodes::InvalidBindName, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("(bind) target must be a name, got: %s"), *DescribeForm(Target)));
				return;
			}
			if (Bindings.Contains(FDslName(Name)))
			{
				Fail(ErrorCodes::DuplicateBindName, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(bind) cannot rebind '%s' - it is already bound. Bindings are immutable aliases. Use a different variable name, or use Blueprint local variables for mutable state."),
					*Name));
				return;
			}
			const TOptional<FBlueprintDslPinRef> Out = EvalExpr(ValExpr, Bindings, Ctx, StmtNote);
			if (bFailed)
			{
				return;
			}
			if (!Out.IsSet())
			{
				Fail(ErrorCodes::BindNoOutput, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(bind %s ...) expression produced no output pin. Use a node call expression, not a literal."), *Name));
				return;
			}
			RegisterBinding(Bindings, Name, Out.GetValue());
		}
	}

	void FBlueprintDslLower::ProcessExit(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx)
	{
		const TCHAR* const Shape = TEXT("(exit `Pin` :`Output` value ...)");
		FString PinName;
		if (Form.Items.Num() < 2 || !Forms::TryNameText(Form.Items[1], PinName) || Form.Items[1].IsKeyword())
		{
			Fail(ErrorCodes::ExitMalformed, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("%s names the exit tunnel's exec input first: %s"), Shape, *DescribeForm(Form)), Form.Line);
			return;
		}
		UEdGraphNode* ExitNode = FindExitTunnel(*Setup.Graph);
		if (!ExitNode)
		{
			Fail(ErrorCodes::ExitMalformed, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("(exit ...) ends a flow of a macro or collapsed graph, and the graph \"%s\" has no exit tunnel. End an event's or function's flow with (return) or by ending the body."),
				*Setup.Graph->GetName()), Form.Line);
			return;
		}
		const FBlueprintDslNodeInfo Info = OpNodeInfo(ExitNode);
		TArray<FString> ExecNames;
		const FBlueprintDslPinInfo* ExecIn = nullptr;
		for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
		{
			if (IsExecPin(Pin))
			{
				ExecNames.Add(Pin.Name);
				ExecIn = !ExecIn && Pin.Name.Equals(PinName, ESearchCase::CaseSensitive) ? &Pin : ExecIn;
			}
		}
		if (!ExecIn)
		{
			FailSchema(ErrorCodes::UnknownArrivalPin, FString::Printf(
				TEXT("(exit `%s` ...): the exit tunnel of \"%s\" has no exec input \"%s\". Available: %s"),
				*PinName, *Setup.Graph->GetName(), *PinName, *NameListText(ExecNames)), Info, Form.Line);
			return;
		}
		// Output values evaluate first, so an impure one chains onto the pending exec ahead of the exit.
		const TArray<const FBlueprintDslPinInfo*> Ins = DataIns(Info);
		TArray<TPair<const FBlueprintDslPinInfo*, const FDslForm*>> Outputs;
		TArray<TOptional<FBlueprintDslPinRef>> PreValues;
		for (int32 Index = 2; Index < Form.Items.Num(); Index += 2)
		{
			const FDslForm& Key = Form.Items[Index];
			if (!Key.IsKeyword() || Key.IsMetaKeyword() || Index + 1 >= Form.Items.Num())
			{
				Fail(ErrorCodes::ExitMalformed, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("%s takes output values as :`Output` value pairs after the pin, got: %s"), Shape, *DescribeForm(Key)), Form.Line);
				return;
			}
			const FString Output = Key.KeywordBody();
			const FBlueprintDslPinInfo* const* Pin = Ins.FindByPredicate([&Output](const FBlueprintDslPinInfo* Candidate)
			{
				return Names::EqualsNoCase(Candidate->Name, Output);
			});
			if (!Pin)
			{
				TArray<FString> DataNames;
				for (const FBlueprintDslPinInfo* Candidate : Ins)
				{
					DataNames.Add(Candidate->Name);
				}
				FailSchema(ErrorCodes::UnknownPin, FString::Printf(
					TEXT("(exit `%s` ...): the exit tunnel of \"%s\" has no output \"%s\". Available: %s"),
					*PinName, *Setup.Graph->GetName(), *Output, *NameListText(DataNames)), Info, Form.Line);
				return;
			}
			const FDslForm& Value = Form.Items[Index + 1];
			/** The exit tunnel holds one value per output, so every flow that leaves through it gives an output the same
			 *  value, and a later flow that repeats it wires nothing more. */
			if (const FDslForm* Given = ExitOutputValues.Find((*Pin)->Name))
			{
				if (!Given->Equals(Value, /*bIgnoreMetaKeywords*/ true))
				{
					FailSchema(ErrorCodes::ExitMalformed, FString::Printf(
						TEXT("(exit `%s` ...): another flow already gives output \"%s\" the value %s, and the exit tunnel of \"%s\" holds one value per output. Give every flow the same value, for example a name bound before the flows split."),
						*PinName, *(*Pin)->Name, *DescribeForm(*Given), *Setup.Graph->GetName()), Info, Form.Line);
					return;
				}
				continue;
			}
			ExitOutputValues.Add((*Pin)->Name, Value);
			Outputs.Emplace(*Pin, &Value);
			PreValues.Add(PreEvalArg(Value, Bindings, Ctx));
			if (bFailed)
			{
				return;
			}
		}
		// The exit tunnel is kept, so its output defaults change in place and the transaction records them.
		if (!Outputs.IsEmpty())
		{
			ExitNode->Modify();
		}
		for (int32 Index = 0; Index < Outputs.Num(); ++Index)
		{
			// The text gives this output its value, so a link the output had before goes.
			for (const FBlueprintDslPinRef& Linked : Outputs[Index].Key->ConnectedPins)
			{
				OpDisconnect(Linked, Outputs[Index].Key->PinId);
			}
			WireWithPre(*Outputs[Index].Value, *Outputs[Index].Key, PreValues[Index], Bindings, Ctx);
			if (bFailed)
			{
				return;
			}
		}
		for (const FBlueprintDslPinRef& Pending : Ctx.PendingExec)
		{
			OpConnect(Pending, ExecIn->PinId);
		}
		Ctx.PendingExec.Reset();
	}

	void FBlueprintDslLower::ProcessReturn(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx)
	{
		const int32 ValueCount = Form.Items.Num() - 1;
		if (!FindReturnNode())
		{
			if (ValueCount > 0)
			{
				bool bFunctionGraph = false;
				for (UEdGraphNode* Node : OpGetNodes())
				{
					bFunctionGraph |= IsFunctionEntryInfo(OpNodeInfo(Node));
				}
				Fail(ErrorCodes::ReturnCountMismatch, EGraphDslErrorKind::BadArgs, bFunctionGraph
					? FString::Printf(TEXT("(return) has %d value(s) but the function has no return values. Add an output to the function, or use a bare (return)."), ValueCount)
					: FString::Printf(TEXT("(return) has %d value(s) but an event graph cannot return values. Use a bare (return), or move the logic into a function with outputs."), ValueCount));
				return;
			}
			// EventGraph and other non-returning graphs: a no-op exec terminator.
			Ctx.PendingExec.Reset();
			return;
		}
		// Values evaluate first so an impure one chains onto the pending exec ahead of the result node.
		TArray<TOptional<FBlueprintDslPinRef>> PreValues;
		for (int32 ValueIndex = 0; ValueIndex < ValueCount; ++ValueIndex)
		{
			const FDslForm& Value = Form.Items[ValueIndex + 1];
			PreValues.Add(PreEvalArg(Value, Bindings, Ctx));
			if (bFailed)
			{
				return;
			}
		}
		UEdGraphNode* RetNode = Create(ReturnNodeType());
		if (bFailed || !RetNode)
		{
			return;
		}
		const FBlueprintDslNodeInfo Info = OpNodeInfo(RetNode);
		WireExec(Info, Ctx);
		Ctx.PendingExec.Reset();
		const TArray<const FBlueprintDslPinInfo*> Ins = DataIns(Info);
		if (ValueCount > Ins.Num())
		{
			TArray<FString> Names;
			for (const FBlueprintDslPinInfo* Pin : Ins)
			{
				Names.Add(Pin->Name);
			}
			FailSchema(ErrorCodes::ReturnCountMismatch, FString::Printf(
				TEXT("(return) has %d value(s) but function has %d return pin(s). Available: %s"),
				ValueCount, Ins.Num(), *NameListText(Names)), Info);
			return;
		}
		for (int32 ValueIndex = 0; ValueIndex < ValueCount; ++ValueIndex)
		{
			WireWithPre(Form.Items[ValueIndex + 1], *Ins[ValueIndex], PreValues[ValueIndex], Bindings, Ctx);
			if (bFailed)
			{
				return;
			}
		}
	}

	void FBlueprintDslLower::ProcessIf(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx)
	{
		if (Form.Items.Num() < 2)
		{
			Fail(ErrorCodes::MissingCondition, EGraphDslErrorKind::BadArgs, TEXT("(if) requires a condition"));
			return;
		}
		const FDslForm* CondForm = &Form.Items[1];
		TArray<FDslForm> Body = SliceBody(Form, 2);
		TArray<FDslForm> ThenStmts = Body;
		TArray<FDslForm> ElseStmts;
		const FDslForm* ElifForm = nullptr;
		if (!Body.IsEmpty() && IsListLike(Body.Last()) && !Body.Last().Items.IsEmpty())
		{
			const FDslForm& Last = Body.Last();
			if (IsSymbolForm(Last.Items[0]))
			{
				if (IsSymbolNamed(Last.Items[0], TEXT("else")))
				{
					ElseStmts = SliceBody(Last, 1);
					ThenStmts = Body;
					ThenStmts.Pop();
				}
				else if (IsSymbolNamed(Last.Items[0], TEXT("elif")))
				{
					ElifForm = &Body.Last();
					ThenStmts = Body;
					ThenStmts.Pop();
				}
			}
		}
		/** A read prints a Branch whose true side just continues as (if (not c) body), so that
		 *  writes back as the same Branch on c with the body on its false side. */
		if (!ElifForm && ElseStmts.IsEmpty() && IsListForm(*CondForm) && CondForm->Items.Num() == 2
			&& IsSymbolNamed(CondForm->Items[0], TEXT("not")))
		{
			CondForm = &CondForm->Items[1];
			Swap(ThenStmts, ElseStmts);
		}
		const FDslForm& Cond = *CondForm;

		// Evaluate list conditions except stale references, which wiring resolves later.
		const TOptional<FBlueprintDslPinRef> CondPre = IsListLike(Cond) && !IsStaleForm(Cond)
			? EvalExpr(Cond, Bindings, Ctx)
			: TOptional<FBlueprintDslPinRef>();
		if (bFailed)
		{
			return;
		}
		UEdGraphNode* Branch = Create(BranchType());
		if (bFailed || !Branch)
		{
			return;
		}
		const FString Via = ConsumeStmtMeta(Branch);
		const FBlueprintDslNodeInfo Info = OpNodeInfo(Branch);
		WireExec(Info, Ctx, Via);
		WireCondition(Info, Cond, Bindings, CondPre);
		if (bFailed)
		{
			return;
		}

		const TOptional<FBlueprintDslPinRef> ThenOut = ExecOut(Info, PinThen);
		const TOptional<FBlueprintDslPinRef> ElseOut = ExecOut(Info, PinElse);

		TOptional<FLowerCtx> ThenCtx;
		if (ThenOut.IsSet() && !ThenStmts.IsEmpty())
		{
			ThenCtx.Emplace();
			ThenCtx->PendingExec.Add(ThenOut.GetValue());
			ThenCtx->BreakPin = Ctx.BreakPin;
			ThenCtx->bInWhile = Ctx.bInWhile;
			// Branch arms share bindings; loop bodies use a child scope.
			ProcessStmts(ThenStmts, Bindings, ThenCtx.GetValue());
			if (bFailed)
			{
				return;
			}
		}

		if (ElifForm && ElseOut.IsSet())
		{
			// Elif is a nested branch on the preceding false output.
			FLowerCtx ElseCtx;
			ElseCtx.PendingExec.Add(ElseOut.GetValue());
			ElseCtx.BreakPin = Ctx.BreakPin;
			ElseCtx.bInWhile = Ctx.bInWhile;
			FDslForm NestedIf = FDslForm::MakeList({});
			NestedIf.Items.Add(FDslForm::MakeSymbol(TEXT("if")));
			for (int32 ElifIndex = 1; ElifIndex < ElifForm->Items.Num(); ++ElifIndex)
			{
				NestedIf.Items.Add(ElifForm->Items[ElifIndex]);
			}
			ProcessStmts({ NestedIf }, Bindings, ElseCtx);
			if (bFailed)
			{
				return;
			}
			Ctx.PendingExec = MergeBranchExec(ThenCtx.IsSet() ? &ThenCtx->PendingExec : nullptr, ThenOut, ElseCtx.PendingExec);
		}
		else if (ElseOut.IsSet() && !ElseStmts.IsEmpty())
		{
			FLowerCtx ElseCtx;
			ElseCtx.PendingExec.Add(ElseOut.GetValue());
			ElseCtx.BreakPin = Ctx.BreakPin;
			ElseCtx.bInWhile = Ctx.bInWhile;
			ProcessStmts(ElseStmts, Bindings, ElseCtx);
			if (bFailed)
			{
				return;
			}
			Ctx.PendingExec = MergeBranchExec(ThenCtx.IsSet() ? &ThenCtx->PendingExec : nullptr, ThenOut, ElseCtx.PendingExec);
		}
		else
		{
			// No else: Branch.False and end of then-body both continue after the if.
			TArray<FBlueprintDslPinRef> Pending;
			if (ElseOut.IsSet())
			{
				Pending.Add(ElseOut.GetValue());
			}
			if (ThenCtx.IsSet())
			{
				Pending.Append(ThenCtx->PendingExec);
			}
			else if (ThenOut.IsSet())
			{
				Pending.Add(ThenOut.GetValue());
			}
			Ctx.PendingExec = MoveTemp(Pending);
		}
	}

	void FBlueprintDslLower::ProcessFor(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx)
	{
		if (Form.Items.Num() < 3)
		{
			Fail(ErrorCodes::MalformedFor, EGraphDslErrorKind::BadArgs, TEXT("(for) requires a variable and an iterable"));
			return;
		}
		/** The loop variable is a name ('_' discards it) or, for array loops, an
		 *  (element index) pair of names binding both loop outputs. */
		FString VarName;
		FString IdxName;
		if (IsListForm(Form.Items[1]) && Form.Items[1].Items.Num() == 2)
		{
			if (!Forms::TryNameText(Form.Items[1].Items[0], VarName)
				|| !Forms::TryNameText(Form.Items[1].Items[1], IdxName))
			{
				Fail(ErrorCodes::MalformedFor, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("(for (element index) ...) takes two names, got: %s"), *DescribeForm(Form.Items[1])));
				return;
			}
		}
		else if (!Forms::TryNameText(Form.Items[1], VarName))
		{
			Fail(ErrorCodes::MalformedFor, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("(for) variable must be a name, got: %s"), *DescribeForm(Form.Items[1])));
			return;
		}
		const FDslForm& IterExpr = Form.Items[2];
		const TArray<FDslForm> BodyStmts = SliceBody(Form, 3);
		if (IsListLike(IterExpr) && !IterExpr.Items.IsEmpty()
			&& IsSymbolNamed(IterExpr.Items[0], TEXT("range")))
		{
			if (!IdxName.IsEmpty())
			{
				Fail(ErrorCodes::MalformedFor, EGraphDslErrorKind::BadArgs,
					TEXT("(for (element index) ...) does not apply to (range ...) loops - the single variable IS the index"));
				return;
			}
			ProcessForRange(VarName, IterExpr, BodyStmts, Bindings, Ctx);
		}
		else
		{
			ProcessForEach(VarName, IdxName, IterExpr, BodyStmts, Bindings, Ctx);
		}
	}

	void FBlueprintDslLower::ProcessLoopBody(const TOptional<FBlueprintDslPinRef>& BodyOut, const TOptional<FBlueprintDslPinRef>& DoneOut,
		const FString& VarName, const TOptional<FBlueprintDslPinRef>& VarPin,
		const FString& IdxName, const TOptional<FBlueprintDslPinRef>& IdxPin, const FBlueprintDslNodeInfo& Info,
		const TArray<FDslForm>& BodyStmts, FBindings& Bindings, bool bHasBreak, FLowerCtx& Ctx)
	{
		FBindings Inner = Bindings;
		if (VarPin.IsSet() && !VarName.Equals(TEXT("_"), ESearchCase::CaseSensitive))
		{
			RegisterBinding(Inner, VarName, VarPin.GetValue());
		}
		if (IdxPin.IsSet() && !IdxName.IsEmpty() && !IdxName.Equals(TEXT("_"), ESearchCase::CaseSensitive))
		{
			RegisterBinding(Inner, IdxName, IdxPin.GetValue());
		}
		if (BodyOut.IsSet())
		{
			TOptional<FBlueprintDslPinRef> BodyBreakPin = Ctx.BreakPin;
			bool bBodyInWhile = Ctx.bInWhile;
			if (bHasBreak)
			{
				for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
				{
					if (IsExecPin(Pin) && Pin.Name.Equals(TEXT("Break"), ESearchCase::CaseSensitive))
					{
						BodyBreakPin = Pin.PinId;
						bBodyInWhile = false;
						break;
					}
				}
			}
			FLowerCtx BodyCtx;
			BodyCtx.PendingExec.Add(BodyOut.GetValue());
			BodyCtx.BreakPin = BodyBreakPin;
			BodyCtx.bInWhile = bBodyInWhile;
			ProcessStmts(BodyStmts, Inner, BodyCtx);
			if (bFailed)
			{
				return;
			}
		}
		Ctx.PendingExec.Reset();
		if (DoneOut.IsSet())
		{
			Ctx.PendingExec.Add(DoneOut.GetValue());
		}
	}

	void FBlueprintDslLower::ProcessForRange(const FString& VarName, const FDslForm& RangeForm, const TArray<FDslForm>& BodyStmts, FBindings& Bindings, FLowerCtx& Ctx)
	{
		const int32 ArgCount = RangeForm.Items.Num() - 1;
		FDslForm StartExpr;
		FDslForm StopExpr;
		if (ArgCount == 1)
		{
			StartExpr = FDslForm::MakeInt(0);
			StopExpr = RangeForm.Items[1];
		}
		else if (ArgCount == 2)
		{
			StartExpr = RangeForm.Items[1];
			StopExpr = RangeForm.Items[2];
		}
		else
		{
			Fail(ErrorCodes::MalformedRange, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("(range) takes 1 or 2 args, got %d"), ArgCount));
			return;
		}

		FDslForm LastExpr;
		// Non-integer stops become expressions so ordinary type validation reports errors.
		if (StopExpr.Kind == EDslFormKind::Int)
		{
			LastExpr = FDslForm::MakeInt(StopExpr.IntValue - 1);
		}
		else
		{
			LastExpr = FDslForm::MakeList({});
			LastExpr.Items.Add(FDslForm::MakeSymbol(TEXT("-")));
			LastExpr.Items.Add(StopExpr);
			LastExpr.Items.Add(FDslForm::MakeInt(1));
		}

		// A (goto _label :!via `Break`) elsewhere in the document also needs the break-capable node.
		const bool bHasBreak = ContainsBreak(BodyStmts) || LabelsEnteredViaBreak.Contains(FDslName(PendingStmtLabel));
		const FString LoopType = bHasBreak ? ForLoopBreakType() : ForLoopType();
		const TOptional<FBlueprintDslPinRef> PreStart = PreEvalArg(StartExpr, Bindings, Ctx);
		const TOptional<FBlueprintDslPinRef> PreLast = PreEvalArg(LastExpr, Bindings, Ctx);
		if (bFailed)
		{
			return;
		}
		UEdGraphNode* Loop = Create(LoopType);
		if (bFailed || !Loop)
		{
			return;
		}
		const FString Via = ConsumeStmtMeta(Loop);
		const FBlueprintDslNodeInfo Info = OpNodeInfo(Loop);
		WireExec(Info, Ctx, Via);

		const FBlueprintDslPinInfo* FirstPin = nullptr;
		const FBlueprintDslPinInfo* LastPin = nullptr;
		for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
		{
			if (Pin.Name.Equals(PinFirstIndex, ESearchCase::CaseSensitive) && !FirstPin)
			{
				FirstPin = &Pin;
			}
			if (Pin.Name.Equals(PinLastIndex, ESearchCase::CaseSensitive) && !LastPin)
			{
				LastPin = &Pin;
			}
		}
		if (FirstPin)
		{
			WireWithPre(StartExpr, *FirstPin, PreStart, Bindings, Ctx);
		}
		if (LastPin)
		{
			WireWithPre(LastExpr, *LastPin, PreLast, Bindings, Ctx);
		}
		if (bFailed)
		{
			return;
		}

		TOptional<FBlueprintDslPinRef> IdxPin;
		for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
		{
			if (Pin.Name.Equals(PinIndex, ESearchCase::CaseSensitive))
			{
				IdxPin = Pin.PinId;
				break;
			}
		}
		const TOptional<FBlueprintDslPinRef> BodyOut = ExecOut(Info, PinLoopBody);
		const TOptional<FBlueprintDslPinRef> DoneOut = ExecOut(Info, PinCompleted);
		ProcessLoopBody(BodyOut, DoneOut, VarName, IdxPin, FString(), TOptional<FBlueprintDslPinRef>(), Info, BodyStmts, Bindings, bHasBreak, Ctx);
	}

	void FBlueprintDslLower::ProcessForEach(const FString& VarName, const FString& IdxName, const FDslForm& IterExpr, const TArray<FDslForm>& BodyStmts, FBindings& Bindings, FLowerCtx& Ctx)
	{
		// A (goto _label :!via `Break`) elsewhere in the document also needs the break-capable node.
		const bool bHasBreak = ContainsBreak(BodyStmts) || LabelsEnteredViaBreak.Contains(FDslName(PendingStmtLabel));
		const FString LoopType = bHasBreak ? ForEachBreakType() : ForEachLoopType();
		// Stale array references defer wiring until the loop's Array pin exists.
		const TOptional<FBlueprintDslPinRef> IterPre = IsStaleForm(IterExpr)
			? TOptional<FBlueprintDslPinRef>()
			: EvalExpr(IterExpr, Bindings, Ctx);
		if (bFailed)
		{
			return;
		}
		UEdGraphNode* Loop = Create(LoopType);
		if (bFailed || !Loop)
		{
			return;
		}
		const FString Via = ConsumeStmtMeta(Loop);
		const FBlueprintDslNodeInfo Info = OpNodeInfo(Loop);
		WireExec(Info, Ctx, Via);

		const FBlueprintDslPinInfo* ArrayPin = nullptr;
		for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
		{
			if (Pin.Name.Equals(PinArray, ESearchCase::CaseSensitive))
			{
				ArrayPin = &Pin;
				break;
			}
		}
		if (ArrayPin && IterPre.IsSet())
		{
			OpConnect(IterPre.GetValue(), ArrayPin->PinId);
		}
		else if (ArrayPin && IsStaleForm(IterExpr))
		{
			RecordStaleWire(IterExpr, *ArrayPin);
		}

		TOptional<FBlueprintDslPinRef> ElemPin;
		TOptional<FBlueprintDslPinRef> IdxPin;
		for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
		{
			if (Pin.Name.Equals(PinArrayElement, ESearchCase::CaseSensitive))
			{
				ElemPin = Pin.PinId;
			}
			else if (Pin.Name.Equals(PinArrayIndex, ESearchCase::CaseSensitive))
			{
				IdxPin = Pin.PinId;
			}
		}
		const TOptional<FBlueprintDslPinRef> BodyOut = ExecOut(Info, PinLoopBody);
		const TOptional<FBlueprintDslPinRef> DoneOut = ExecOut(Info, PinCompleted);
		ProcessLoopBody(BodyOut, DoneOut, VarName, ElemPin, IdxName, IdxPin, Info, BodyStmts, Bindings, bHasBreak, Ctx);
	}

	void FBlueprintDslLower::ProcessWhile(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx)
	{
		if (Form.Items.Num() < 2)
		{
			Fail(ErrorCodes::MissingCondition, EGraphDslErrorKind::BadArgs, TEXT("(while) requires a condition"));
			return;
		}
		const FDslForm& Cond = Form.Items[1];
		const TArray<FDslForm> BodyStmts = SliceBody(Form, 2);

		// Evaluate list conditions except stale references, which wiring resolves later.
		const TOptional<FBlueprintDslPinRef> CondPre = IsListLike(Cond) && !IsStaleForm(Cond)
			? EvalExpr(Cond, Bindings, Ctx)
			: TOptional<FBlueprintDslPinRef>();
		if (bFailed)
		{
			return;
		}
		UEdGraphNode* Loop = Create(WhileLoopType());
		if (bFailed || !Loop)
		{
			return;
		}
		const FString Via = ConsumeStmtMeta(Loop);
		const FBlueprintDslNodeInfo Info = OpNodeInfo(Loop);
		WireExec(Info, Ctx, Via);
		WireCondition(Info, Cond, Bindings, CondPre);
		if (bFailed)
		{
			return;
		}

		const TOptional<FBlueprintDslPinRef> BodyOut = ExecOut(Info, PinLoopBody);
		const TOptional<FBlueprintDslPinRef> DoneOut = ExecOut(Info, PinCompleted);

		if (BodyOut.IsSet())
		{
			// An enclosing loop's Break is out of reach: wiring it would exit that loop, not this one.
			FLowerCtx BodyCtx;
			BodyCtx.PendingExec.Add(BodyOut.GetValue());
			BodyCtx.bInWhile = true;
			FBindings BodyBindings = Bindings;
			ProcessStmts(BodyStmts, BodyBindings, BodyCtx);
			if (bFailed)
			{
				return;
			}
		}

		Ctx.PendingExec.Reset();
		if (DoneOut.IsSet())
		{
			Ctx.PendingExec.Add(DoneOut.GetValue());
		}
	}

	void FBlueprintDslLower::ProcessSectionedEntryBody(const TArray<FDslForm>& BodyStmts,
		const FBlueprintDslNodeInfo& EventInfo, FBindings& Bindings, FLowerCtx& Ctx)
	{
		auto AvailablePins = [&EventInfo]()
		{
			TArray<FString> Available;
			for (const FBlueprintDslPinInfo& Pin : EventInfo.OutputPins)
			{
				if (IsExecPin(Pin))
				{
					Available.Add(Pin.Name);
				}
			}
			return Available;
		};
		/** The raise hoists shared pure expressions ahead of the sections; they carry no
		 *  flow, so they lower with no pending execution before the sections wire pins. */
		int32 SectionStart = 0;
		while (SectionStart < BodyStmts.Num() && !IsExecContForm(BodyStmts[SectionStart]))
		{
			++SectionStart;
		}
		// A nonempty body needs a named exec section because the entry has no unnamed flow.
		if (SectionStart == BodyStmts.Num() && !BodyStmts.IsEmpty())
		{
			Fail(ErrorCodes::EntrySectionRequired, EGraphDslErrorKind::BadArgs, FString::Printf(
				TEXT("this entry takes its flow in (:`Pin` ...) sections. Available: %s"),
				*NameListText(AvailablePins())), BodyStmts[0].Line);
			return;
		}
		if (SectionStart > 0)
		{
			const TArray<FDslForm> Hoisted(BodyStmts.GetData(), SectionStart);
			FLowerCtx HoistCtx;
			ProcessStmts(Hoisted, Bindings, HoistCtx);
			if (bFailed)
			{
				return;
			}
		}
		int32 Index = SectionStart;
		TSet<FString> Seen;
		TArray<FBlueprintDslPinRef> JoinPending;
		for (; Index < BodyStmts.Num() && IsExecContForm(BodyStmts[Index]); ++Index)
		{
			const FDslForm& Item = BodyStmts[Index];
			const FString PinName = Item.Items[0].KeywordBody();
			if (Seen.Contains(PinName.ToLower()))
			{
				Fail(ErrorCodes::MalformedCase, EGraphDslErrorKind::BadArgs, FString::Printf(
					TEXT("duplicate entry section \"%s\""), *PinName), Item.Line);
				return;
			}
			Seen.Add(PinName.ToLower());
			const TOptional<FBlueprintDslPinRef> ExecPin = ExecOut(EventInfo, PinName);
			if (!ExecPin.IsSet())
			{
				FailSchema(ErrorCodes::UnknownExecOutput, FString::Printf(
					TEXT("Unknown exec output \"%s\" on %s. Available: %s"),
					*PinName, *EventInfo.TypeId, *NameListText(AvailablePins())), EventInfo);
				return;
			}
			if (Item.Items.Num() > 1)
			{
				const TArray<FDslForm> SectionStmts = SliceBody(Item, 1);
				FLowerCtx ContCtx;
				ContCtx.PendingExec.Add(ExecPin.GetValue());
				// Sibling sections share the accumulating binding scope.
				ProcessStmts(SectionStmts, Bindings, ContCtx);
				if (bFailed)
				{
					return;
				}
				JoinPending.Append(ContCtx.PendingExec);
			}
			// A bare (:name) section leaves its pin unwired.
		}
		// Statements after the sections join every section's dangling end.
		if (Index < BodyStmts.Num() && JoinPending.IsEmpty())
		{
			Fail(ErrorCodes::UnreachableCode, EGraphDslErrorKind::BadArgs, TEXT(
				"statements after the sections are unreachable: no section flow falls through to them"),
				BodyStmts[Index].Line);
			return;
		}
		Ctx.PendingExec = MoveTemp(JoinPending);
		const TArray<FDslForm> Trailing(BodyStmts.GetData() + Index, BodyStmts.Num() - Index);
		ProcessStmts(Trailing, Bindings, Ctx);
	}

	void FBlueprintDslLower::ProcessSwitch(const FDslForm& Form, FBindings& Bindings, FLowerCtx& Ctx)
	{
		if (Form.Items.Num() < 3)
		{
			Fail(ErrorCodes::MalformedSwitch, EGraphDslErrorKind::BadArgs, TEXT("(switch) requires a node type ID and a value: (switch int value (:Case ...))"));
			return;
		}
		// Accept a short alias or a complete node type id.
		FString TypeId;
		if (!Forms::TryNameText(Form.Items[1], TypeId))
		{
			Fail(ErrorCodes::MalformedSwitch, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("(switch) node type must be a name, got: %s"), *DescribeForm(Form.Items[1])));
			return;
		}
		if (const FString Mapped = SwitchTypeIdForAlias(TypeId); !Mapped.IsEmpty())
		{
			TypeId = Mapped;
		}
		const FDslForm& ValueExpr = Form.Items[2];

		const TOptional<FBlueprintDslPinRef> ValuePre = PreEvalArg(ValueExpr, Bindings, Ctx);
		if (bFailed)
		{
			return;
		}
		/** The dialect's head rule: '|' marks a node id (the alias tokens above); a bare name is
		 *  a type reference, which in switch position names the enum or the switchable type
		 *  (GameplayTag and kin) to switch on. */
		int32 PipeIndex = INDEX_NONE;
		const bool bNodeToken = TypeId.FindChar(TEXT('|'), PipeIndex);
		UEdGraphNode* Node = nullptr;
		{
			TGuardValue<bool> WrittenHead(bCreatingWrittenHead, true);
			Node = Create(TypeId, bNodeToken ? EBpMemberOpKind::CallOrGet : EBpMemberOpKind::SwitchOnType);
		}
		if (bFailed || !Node)
		{
			return;
		}
		const FString Via = ConsumeStmtMeta(Node);

		TArray<FString> CaseNames;
		// Case pins become FNames, which fold case.
		TSet<FString> SeenCases;
		for (int32 CaseIndex = 3; CaseIndex < Form.Items.Num(); ++CaseIndex)
		{
			const FDslForm& Item = Form.Items[CaseIndex];
			// Non-continuation items keep the clearer shape error in the wiring loop below.
			if (!IsExecContForm(Item)
				|| Names::EqualsNoCase(Item.Items[0].KeywordBody(), TEXT("default")))
			{
				continue;
			}
			const FString CaseName = Item.Items[0].KeywordBody();
			// Every switch kind names its cases now, and a duplicate silently loses a body.
			if (CaseName.IsEmpty())
			{
				Fail(ErrorCodes::MalformedCase, EGraphDslErrorKind::BadArgs, TEXT("(switch) case names must not be empty"));
				return;
			}
			if (SeenCases.Contains(CaseName.ToLower()))
			{
				Fail(ErrorCodes::MalformedCase, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("duplicate (switch) case \"%s\""), *CaseName));
				return;
			}
			SeenCases.Add(CaseName.ToLower());
			CaseNames.Add(CaseName);
		}
		if (!CaseNames.IsEmpty() && Setup.Graph != nullptr)
		{
			/** Name cases when the node supports them. Switches that derive case names elsewhere,
			 * such as enum switches, report false and need only anonymous pin growth. */
			const bool bNamed = OpSetSwitchCaseNames(Node, CaseNames);
			if (bFailed)
			{
				return;
			}
			if (!bNamed)
			{
				for (int32 GrowIndex = 0; GrowIndex < CaseNames.Num(); ++GrowIndex)
				{
					OpAddSwitchPin(Node);
					if (bFailed)
					{
						return;
					}
				}
			}
		}

		const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
		WireExec(Info, Ctx, Via);
		Ctx.PendingExec.Reset(); // switch severs the enclosing exec flow

		const TArray<const FBlueprintDslPinInfo*> Ins = DataIns(Info);
		if (!Ins.IsEmpty())
		{
			WireWithPre(ValueExpr, *Ins[0], ValuePre, Bindings, Ctx);
			if (bFailed)
			{
				return;
			}
		}

		FBindings CasesBindings = Bindings;
		// Case-body bindings remain visible after the switch in emission order.
		TSet<FDslName> PreCaseKeys;
		for (const TPair<FDslName, FBlueprintDslPinRef>& Pair : CasesBindings)
		{
			PreCaseKeys.Add(Pair.Key);
		}
		// Dangling case ends rejoin at the statement after the switch.
		TArray<FBlueprintDslPinRef> JoinPending;
		for (int32 CaseIndex = 3; CaseIndex < Form.Items.Num(); ++CaseIndex)
		{
			const FDslForm& Item = Form.Items[CaseIndex];
			if (!IsExecContForm(Item))
			{
				Fail(ErrorCodes::MalformedCase, EGraphDslErrorKind::BadArgs, FString::Printf(TEXT("(switch) continuation must be (:CaseName stmts...), got: %s"), *DescribeForm(Item)));
				return;
			}
			const FString PinName = Item.Items[0].KeywordBody();
			const TOptional<FBlueprintDslPinRef> ExecPin = ExecOut(Info, PinName);
			if (!ExecPin.IsSet())
			{
				TArray<FString> Available;
				for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
				{
					if (IsExecPin(Pin))
					{
						Available.Add(Pin.Name);
					}
				}
				FailSchema(ErrorCodes::UnknownExecOutput, FString::Printf(TEXT("Unknown exec output \"%s\" on %s. Available: %s"),
					*PinName, *TypeId, *NameListText(Available)), Info);
				return;
			}
			if (Item.Items.Num() > 1)
			{
				const TArray<FDslForm> CaseStmts = SliceBody(Item, 1);
				FLowerCtx ContCtx;
				ContCtx.PendingExec.Add(ExecPin.GetValue());
				ContCtx.BreakPin = Ctx.BreakPin;
				ContCtx.bInWhile = Ctx.bInWhile;
				// Sibling cases share the accumulating binding scope.
				ProcessStmts(CaseStmts, CasesBindings, ContCtx);
				if (bFailed)
				{
					return;
				}
				JoinPending.Append(ContCtx.PendingExec);
			}
			// A bare (:name) case leaves its pin unwired.
		}
		for (const TPair<FDslName, FBlueprintDslPinRef>& Pair : CasesBindings)
		{
			if (!PreCaseKeys.Contains(Pair.Key))
			{
				Bindings.Add(Pair.Key, Pair.Value);
			}
		}
		Ctx.PendingExec = MoveTemp(JoinPending);
	}
}
