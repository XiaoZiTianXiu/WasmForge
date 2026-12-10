// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Lower's guarded wrappers over the FBlueprintDslOps seam.

#include "BlueprintDslLower.h"

#include "BlueprintDslShared.h"
#include "BlueprintReferences/BlueprintReferenceGrammar.h"
#include "CoreGlobals.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "Engine/Blueprint.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Misc/ITransaction.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/UnrealType.h"

namespace UE::GraphDsl::BlueprintDsl
{
	// Failure handling

	void FBlueprintDslLower::Fail(FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message, int32 Line)
	{
		if (!bFailed)
		{
			bFailed = true;
			Diags.Fail(ErrorCode, Kind, Message, FString(), Line);
		}
	}

	void FBlueprintDslLower::FailSchema(FName ErrorCode, const FString& Message, const FBlueprintDslNodeInfo& Info, int32 Line)
	{
		if (!bFailed)
		{
			bFailed = true;
			Diags.FailWithSchema(ErrorCode, EGraphDslErrorKind::Schema, Message, NodeSchemaText(Info), Line);
		}
	}

	void FBlueprintDslLower::WrapStmtContext(const FDslForm& Stmt)
	{
		Diags.WrapForm(DescribeForm(Stmt), Stmt.Line);
	}

	void FBlueprintDslLower::WrapEntryContext(const FString& Head, const FString& Name)
	{
		Diags.SetContextIfEmpty(FString::Printf(TEXT("%s %s"), *Head, *Name));
	}

	namespace
	{
		// A palette type id is Category|Name; the dialect's own pipe forms have no category or name a family.
		bool LooksLikePaletteTypeId(const FString& Head)
		{
			int32 PipeIndex = INDEX_NONE;
			if (!Head.FindChar(TEXT('|'), PipeIndex) || PipeIndex <= 0)
			{
				return false;
			}
			const FString Category = Head.Left(PipeIndex);
			for (const TCHAR* Family : { TEXT("Timeline"), TEXT("AddComponent"), TEXT("Key"), TEXT("Custom"), TEXT("EnhancedInput") })
			{
				if (Category.Equals(Family, ESearchCase::IgnoreCase))
				{
					return false;
				}
			}
			return true;
		}

		/** For a Get<Property> head that names no function, the reference that reads the owner's
		 *  Blueprint-visible property of that name; empty when there is none. */
		FString PropertyReadHint(const FString& Head, const UEdGraph* Graph)
		{
			namespace Refs = UE::BlueprintReferences;
			Refs::EReferenceVerb Verb = Refs::EReferenceVerb::None;
			FString Body;
			FString Owner;
			FString Member;
			FString Ignored;
			if (!Refs::ParseReference(Head, Verb, Body, Ignored) || Verb != Refs::EReferenceVerb::None
				|| !Refs::SplitMemberReference(Body, Owner, Member, Ignored)
				|| Member.Len() <= 3 || !Member.StartsWith(TEXT("Get"), ESearchCase::CaseSensitive))
			{
				return FString();
			}
			const UClass* Class = nullptr;
			if (Owner.Equals(Refs::SelfOwner, ESearchCase::CaseSensitive))
			{
				const UBlueprint* Blueprint = Graph ? FBlueprintEditorUtils::FindBlueprintForGraph(Graph) : nullptr;
				Class = Blueprint ? Blueprint->SkeletonGeneratedClass.Get() : nullptr;
			}
			else if (!Refs::IsReservedOwnerWord(Owner))
			{
				Class = Refs::ResolveOwnerReference(Owner, Ignored);
			}
			const FString PropertyName = Member.RightChop(3);
			const FProperty* Property = Class && Refs::CheckNameLength(PropertyName, Ignored)
				? FindFProperty<FProperty>(Class, FName(*PropertyName)) : nullptr;
			if (!Property || !Property->HasAnyPropertyFlags(CPF_BlueprintVisible))
			{
				return FString();
			}
			return FString::Printf(TEXT(" `%s` is not a Blueprint function; read the %s property as (`%s.%s` target) instead."),
				*Head, *PropertyName, *Owner, *PropertyName);
		}

		/** For an Owner.Variable.Member head whose variable holds a struct, the break that selects the
		 *  member, spelled by its authored name; empty when the head names no struct member. */
		FString StructMemberHint(const FString& Head, const UEdGraph* Graph)
		{
			namespace Refs = UE::BlueprintReferences;
			Refs::EReferenceVerb Verb = Refs::EReferenceVerb::None;
			FString Body;
			FString Owner;
			FString Member;
			FString Ignored;
			FString VariableName;
			FString FieldName;
			if (!Refs::ParseReference(Head, Verb, Body, Ignored) || Verb != Refs::EReferenceVerb::None
				|| !Refs::SplitMemberReference(Body, Owner, Member, Ignored)
				|| !Member.Split(Refs::MemberSeparator, &VariableName, &FieldName) || VariableName.IsEmpty() || FieldName.IsEmpty())
			{
				return FString();
			}
			const UClass* Class = nullptr;
			if (Owner.Equals(Refs::SelfOwner, ESearchCase::CaseSensitive))
			{
				const UBlueprint* Blueprint = Graph ? FBlueprintEditorUtils::FindBlueprintForGraph(Graph) : nullptr;
				Class = Blueprint ? Blueprint->SkeletonGeneratedClass.Get() : nullptr;
			}
			else if (!Refs::IsReservedOwnerWord(Owner))
			{
				Class = Refs::ResolveOwnerReference(Owner, Ignored);
			}
			const FStructProperty* Variable = Class && Refs::CheckNameLength(VariableName, Ignored)
				? FindFProperty<FStructProperty>(Class, FName(*VariableName)) : nullptr;
			if (!Variable || !Variable->Struct)
			{
				return FString();
			}
			const FProperty* Field = nullptr;
			for (TFieldIterator<FProperty> It(Variable->Struct); It && !Field; ++It)
			{
				Field = It->GetName().Equals(FieldName, ESearchCase::CaseSensitive) || It->GetAuthoredName().Equals(FieldName, ESearchCase::CaseSensitive)
					? *It : nullptr;
			}
			if (!Field)
			{
				return FString();
			}
			return FString::Printf(TEXT(" `%s.%s` holds a struct, whose members are not Blueprint members; select one with (.%s (break `%s` (`%s.%s`)))."),
				*Owner, *VariableName, *Field->GetAuthoredName(), *Refs::GetTypeReference(*Variable->Struct), *Owner, *VariableName);
		}
	}

	void FBlueprintDslLower::AppendRefusalHint()
	{
		if (RefusedHead.IsEmpty() || FirstError.Items.IsEmpty())
		{
			return;
		}
		/** Listing the palette can load assets, and the write's transaction is still open until the caller aborts it, so
		 *  nothing the listing touches may be recorded for that undo. */
		TGuardValue<ITransaction*> NoTransaction(GUndo, nullptr);
		FString Hint = PropertyReadHint(RefusedHead, Setup.Graph) + StructMemberHint(RefusedHead, Setup.Graph)
			+ Setup.Ops->SimilarReferencesHint(Setup.Graph, RefusedHead);
		if (bRefusedHeadWasWritten && LooksLikePaletteTypeId(RefusedHead))
		{
			Hint += TEXT(" This looks like a palette type id; Graph DSL call heads are references such as `KismetSystemLibrary.PrintString`. Use FindNodeReferences to look one up.");
		}
		else if (Hint.IsEmpty() && bRefusedHeadWasWritten)
		{
			Hint = TEXT(" Use FindNodeReferences to look up a node's reference.");
		}
		RefusedHead.Reset();
		bRefusedHeadWasWritten = false;
		// The hint follows the refusal itself, ahead of the form context the diagnostics appended.
		FString& Message = FirstError.Items[0].Message;
		const int32 FormContext = Message.Find(TEXT("\n  in: "), ESearchCase::CaseSensitive);
		Message.InsertAt(FormContext == INDEX_NONE ? Message.Len() : FormContext, Hint);
	}

	// Wrappers stop mutating after the first failed operation.

	UEdGraphNode* FBlueprintDslLower::OpCreateNode(const FString& TypeId, FIntPoint Position)
	{
		if (bFailed)
		{
			return nullptr;
		}
		if (UEdGraphNode* Claimed = TakeStatementClaim(TypeId, EBpMemberOpKind::CallOrGet))
		{
			return Claimed;
		}
		if (bFailed)
		{
			return nullptr;
		}
		const FBlueprintDslNodeResult Result = Setup.Ops->CreateNode(Setup.Graph, TypeId, Position);
		if (!Result.bSuccess)
		{
			if (UEdGraphNode* Adopted = Result.bPlacementRefused ? AdoptPreexisting(TypeId, EBpMemberOpKind::CallOrGet) : nullptr)
			{
				return Adopted;
			}
			if (bFailed)
			{
				return nullptr;
			}
			RefusedHead = TypeId;
			bRefusedHeadWasWritten = bCreatingWrittenHead;
			Fail(ErrorCodes::NodeCreateFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
			return nullptr;
		}
		RunCreatedNodes.Add(Result.Node);
		return Result.Node;
	}

	namespace
	{
		// RunMadeLinks' key: one connection as a stable string.
		FString LinkKeyOf(const FBlueprintDslPinRef& OutPin, const FBlueprintDslPinRef& InPin)
		{
			return FString::Printf(TEXT("%s|%d|%s|%d"),
				OutPin.Node ? *OutPin.Node->GetPathName() : TEXT(""), OutPin.IndexId,
				InPin.Node ? *InPin.Node->GetPathName() : TEXT(""), InPin.IndexId);
		}
	}

	void FBlueprintDslLower::OpConnect(const FBlueprintDslPinRef& OutPin, const FBlueprintDslPinRef& InPin)
	{
		if (bFailed)
		{
			return;
		}
		const FBlueprintDslOpResult Result = Setup.Ops->ConnectPins(OutPin, InPin);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::ConnectFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
			return;
		}
		// Preserve links created before a configured anchor severs its previous wiring.
		RunMadeLinks.Add(LinkKeyOf(OutPin, InPin));
		// K2 propagation may have typed a wildcard pin a deferred literal waits on.
		DrainDeferredLiterals(/*bForce*/ false);
	}

	void FBlueprintDslLower::OpDisconnect(const FBlueprintDslPinRef& OutPin, const FBlueprintDslPinRef& InPin)
	{
		if (bFailed)
		{
			return;
		}
		const FBlueprintDslOpResult Result = Setup.Ops->DisconnectPins(OutPin, InPin);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::DisconnectFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
		}
	}

	void FBlueprintDslLower::SeverAnchorLinks(UEdGraphNode* Node)
	{
		// Info is a value snapshot and remains safe while live links are removed.
		const FBlueprintDslNodeInfo Info = OpNodeInfo(Node);
		if (bFailed)
		{
			return;
		}
		for (const FBlueprintDslPinInfo& Pin : Info.InputPins)
		{
			for (const FBlueprintDslPinRef& Src : Pin.ConnectedPins)
			{
				if (!RunMadeLinks.Contains(LinkKeyOf(Src, Pin.PinId)))
				{
					OpDisconnect(Src, Pin.PinId);
					if (bFailed)
					{
						return;
					}
				}
			}
		}
		for (const FBlueprintDslPinInfo& Pin : Info.OutputPins)
		{
			for (const FBlueprintDslPinRef& Dst : Pin.ConnectedPins)
			{
				if (!RunMadeLinks.Contains(LinkKeyOf(Pin.PinId, Dst)))
				{
					OpDisconnect(Pin.PinId, Dst);
					if (bFailed)
					{
						return;
					}
				}
			}
		}
	}

	void FBlueprintDslLower::OpSetPinValue(const FBlueprintDslPinRef& Pin, const FString& Value)
	{
		if (bFailed)
		{
			return;
		}
		const FBlueprintDslOpResult Result = Setup.Ops->SetPinValue(Pin, Value);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::ApplyFailed, Result.Error);
			return;
		}
		// Noted for the end-of-run re-check: a later connection can retype this pin.
		RunValuedNodes.Add(Pin.Node);
	}

	void FBlueprintDslLower::OpSetPinStringTableText(const FBlueprintDslPinRef& Pin, const FString& TableId, const FString& Key)
	{
		if (bFailed)
		{
			return;
		}
		const FBlueprintDslOpResult Result = Setup.Ops->SetPinStringTableText(Pin, TableId, Key);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::UnknownStringTableEntry, EGraphDslErrorKind::BadArgs, Result.Error);
			return;
		}
		RunValuedNodes.Add(Pin.Node);
	}

	bool FBlueprintDslLower::OpRetypePinForValue(const FBlueprintDslPinRef& Pin, const FString& Value, const UScriptStruct* Struct)
	{
		/** A no is ordinary and lets the caller write the value unchanged. A failure means the
		 *  attempted reshape dropped a connection and must stop the mutation. */
		if (bFailed)
		{
			return false;
		}
		const FBlueprintDslBoolResult Result = Setup.Ops->RetypePinForValue(Pin, Value, Struct);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::ApplyFailed, Result.Error);
			return false;
		}
		return Result.bValue;
	}

	bool FBlueprintDslLower::OpExposeAccessorTarget(UEdGraphNode* Node)
	{
		// A node with no hideable target pin leaves the caller to report its own arity error.
		if (bFailed)
		{
			return false;
		}
		const FBlueprintDslBoolResult Result = Setup.Ops->ExposeAccessorTargetPin(Node);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::NodeCreateFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
			return false;
		}
		return Result.bValue;
	}

	void FBlueprintDslLower::OpRevalidateNodeDefaults(UEdGraphNode* Node)
	{
		if (bFailed)
		{
			return;
		}
		const FBlueprintDslOpResult Result = Setup.Ops->RevalidateNodeDefaults(Node);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::PinValueRejected, EGraphDslErrorKind::ApplyFailed, Result.Error);
		}
	}

	FBlueprintDslNodeInfo FBlueprintDslLower::OpNodeInfo(UEdGraphNode* Node)
	{
		if (bFailed)
		{
			return FBlueprintDslNodeInfo();
		}
		FBlueprintDslNodeInfo Info = Setup.Ops->GetNodeInfo(Node);
		if (!Info.Node && Info.TypeId.IsEmpty())
		{
			// The op reports failure as a default-constructed info; treat it as a corrupt graph.
			Fail(ErrorCodes::NodeInfoUnreadable, EGraphDslErrorKind::Internal, TEXT("Could not read node info - graph may be in a bad state."));
		}
		return Info;
	}

	TArray<UEdGraphNode*> FBlueprintDslLower::OpGetNodes()
	{
		if (bFailed)
		{
			return {};
		}
		return Setup.Ops->GetNodes(Setup.Graph);
	}

	void FBlueprintDslLower::OpDeleteNode(UEdGraphNode* Node)
	{
		if (bFailed)
		{
			return;
		}
		const FBlueprintDslOpResult Result = Setup.Ops->DeleteNode(Node);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::NodeDeleteFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
		}
	}

	bool FBlueprintDslLower::OpSetPurity(UEdGraphNode* Node, bool bPure)
	{
		if (bFailed)
		{
			return false;
		}
		const FBlueprintDslBoolResult Result = Setup.Ops->SetNodePurity(Node, bPure);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::PuritySetFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
			return false;
		}
		return Result.bValue;
	}

	bool FBlueprintDslLower::OpSetOptionalPinShown(UEdGraphNode* Node, const FString& MemberName, bool bShown)
	{
		if (bFailed)
		{
			return false;
		}
		const FBlueprintDslBoolResult Result = Setup.Ops->SetOptionalPinShown(Node, MemberName, bShown);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::PinGrowFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
			return false;
		}
		return Result.bValue;
	}

	TArray<FString> FBlueprintDslLower::OpOptionalPinNames(UEdGraphNode* Node)
	{
		if (bFailed)
		{
			return {};
		}
		const FBlueprintDslStringsResult Result = Setup.Ops->OptionalPinNames(Node);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::PinGrowFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
			return {};
		}
		return Result.Values;
	}

	bool FBlueprintDslLower::OpGrowNodePin(UEdGraphNode* Node)
	{
		if (bFailed)
		{
			return false;
		}
		const FBlueprintDslBoolResult Result = Setup.Ops->GrowNodePin(Node);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::PinGrowFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
			return false;
		}
		return Result.bValue;
	}

	bool FBlueprintDslLower::OpAddNamedArgumentPin(UEdGraphNode* Node, const FString& PinName)
	{
		if (bFailed)
		{
			return false;
		}
		const FBlueprintDslBoolResult Result = Setup.Ops->AddNamedArgumentPin(Node, PinName);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::PinGrowFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
			return false;
		}
		return Result.bValue;
	}

	void FBlueprintDslLower::OpAddSwitchPin(UEdGraphNode* Node)
	{
		if (bFailed)
		{
			return;
		}
		// Callers must re-read pins because the provider does not promise that growth occurred.
		const FBlueprintDslBoolResult Result = Setup.Ops->GrowNodePin(Node);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::PinGrowFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
		}
	}

	bool FBlueprintDslLower::OpSetSwitchCaseNames(UEdGraphNode* Node, const TArray<FString>& CaseNames)
	{
		if (bFailed)
		{
			return false;
		}
		const FBlueprintDslBoolResult Result = Setup.Ops->SetSwitchCaseNames(Node, CaseNames);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::SwitchCaseSetFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
			return false;
		}
		return Result.bValue;
	}

	void FBlueprintDslLower::OpSetNodeNote(UEdGraphNode* Node, const FString& Text)
	{
		if (bFailed)
		{
			return;
		}
		const FBlueprintDslOpResult Result = Setup.Ops->SetNodeNote(Node, Text);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::NoteSetFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
		}
	}

	void FBlueprintDslLower::OpSetNodeNotePinned(UEdGraphNode* Node, bool bPinned)
	{
		if (bFailed)
		{
			return;
		}
		const FBlueprintDslOpResult Result = Setup.Ops->SetNodeNotePinned(Node, bPinned);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::NoteSetFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
		}
	}

	UEdGraphNode* FBlueprintDslLower::OpAddCommentBox(const FString& Text, const TArray<UEdGraphNode*>& Nodes)
	{
		if (bFailed)
		{
			return nullptr;
		}
		const FBlueprintDslNodeResult Result = Setup.Ops->AddCommentBox(Setup.Graph, Text, Nodes);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::CommentBoxFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
			return nullptr;
		}
		return Result.Node;
	}

	void FBlueprintDslLower::OpRemoveCommentBox(UEdGraphNode* Box)
	{
		if (bFailed)
		{
			return;
		}
		const FBlueprintDslOpResult Result = Setup.Ops->RemoveCommentBox(Box);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::CommentBoxFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
		}
	}

	TArray<UEdGraphNode*> FBlueprintDslLower::OpListCommentBoxes()
	{
		if (bFailed)
		{
			return {};
		}
		return Setup.Ops->ListCommentBoxes(Setup.Graph);
	}

	void FBlueprintDslLower::OpSetCommentColor(UEdGraphNode* Box, const FLinearColor& Color)
	{
		if (bFailed)
		{
			return;
		}
		const FBlueprintDslOpResult Result = Setup.Ops->SetCommentColor(Box, Color);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::CommentBoxFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
		}
	}

	void FBlueprintDslLower::OpSetCommentFontSize(UEdGraphNode* Box, int32 FontSize)
	{
		if (bFailed)
		{
			return;
		}
		const FBlueprintDslOpResult Result = Setup.Ops->SetCommentFontSize(Box, FontSize);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::CommentBoxFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
		}
	}

	void FBlueprintDslLower::OpSetCreateDelegateEvent(UEdGraphNode* Node, const FString& FunctionName)
	{
		if (bFailed)
		{
			return;
		}
		const FBlueprintDslOpResult Result = Setup.Ops->SetCreateDelegateEvent(Node, FunctionName);
		if (!Result.bSuccess)
		{
			Fail(ErrorCodes::DelegateEventFailed, EGraphDslErrorKind::ApplyFailed, Result.Error);
		}
	}

	TArray<UEdGraphNode*> FBlueprintDslLower::OpNodesInCommentBox(UEdGraphNode* Box)
	{
		if (bFailed)
		{
			return {};
		}
		TArray<UEdGraphNode*> Members;
		for (UEdGraphNode* Member : Setup.Ops->GetCommentInfo(Box).RegisteredMembers)
		{
			Members.Add(Member);
		}
		return Members;
	}
}
