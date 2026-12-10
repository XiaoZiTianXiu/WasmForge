// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimBlueprintDslShared.h"

#include "AnimGraphEditorUtils.h"
#include "AnimBlueprintDslErrorCodes.h"
#include "BlueprintDslGraphExpression.h"
#include "GraphDsl/DslMetaKeywords.h"
#include "GraphDsl/DslRefs.h"
#include "Animation/AnimBlueprint.h"
#include "Animation/AnimNodeBase.h"
#include "AnimGraphNode_Base.h"
#include "AnimGraphNode_BlendStack.h"
#include "AnimGraphNode_StateMachineBase.h"
#include "AnimationBlendStackGraph.h"
#include "AnimStateNode.h"
#include "AnimationGraph.h"
#include "AnimationStateGraph.h"
#include "AnimationStateMachineGraph.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "UObject/UObjectIterator.h"

namespace UE::GraphDsl::AnimBlueprintDsl
{
	void FDiagnostics::Add(FName ErrorCode, EGraphDslErrorKind Kind, const FString& Message, const FString& Context, int32 Line)
	{
		if (Error.Items.IsEmpty())
		{
			Error.Kind = Kind;
		}
		Error.Items.Add(FGraphDslErrorItem{ ErrorCode, Message, Context, Line });
	}

	void FDiagnostics::AddError(const FGraphDslError& InError, const FString& Context)
	{
		if (InError.Items.IsEmpty())
		{
			Add(ErrorCodes::InternalInvariant, EGraphDslErrorKind::Internal,
				TEXT("a step failed and gave no reason."), Context);
			return;
		}
		for (const FGraphDslErrorItem& Item : InError.Items)
		{
			Add(Item.ErrorCode, InError.Kind, Item.Message, Context.IsEmpty() ? Item.Context : Context, Item.Line);
		}
	}

	void FDiagnostics::ExpectSuccess(bool bSucceeded, const FString& Context)
	{
		if (!bSucceeded && !HasErrors())
		{
			Add(ErrorCodes::InternalInvariant, EGraphDslErrorKind::Internal, TEXT("a step failed and gave no reason."), Context);
		}
	}

	bool IsNameLengthOk(const FString& Text, int32 Reserved)
	{
		return Text.Len() + Reserved < NAME_SIZE;
	}

	bool CheckNameLength(const FString& Text, int32 Reserved, const TCHAR* What, FDiagnostics& Diagnostics, const FString& Context, int32 Line)
	{
		if (IsNameLengthOk(Text, Reserved))
		{
			return true;
		}
		Diagnostics.Add(ErrorCodes::NameTooLong, EGraphDslErrorKind::BadArgs,
			FString::Printf(TEXT("%s is %d characters long, and a name here can have at most %d."), What, Text.Len(), NAME_SIZE - 1 - Reserved), Context, Line);
		return false;
	}

	bool ClearExpressionInput(UEdGraph& Graph, UEdGraphNode& Node, const FString& PinName, FDiagnostics& Diagnostics, const FString& Context)
	{
		const UEdGraphPin* Pin = Node.FindPin(FName(*PinName, FNAME_Find), EGPD_Input);
		if (Pin == nullptr || Pin->LinkedTo.IsEmpty())
		{
			return true;
		}
		TArray<BlueprintDsl::FBlueprintDslExpressionInput> Inputs;
		Inputs.Add(BlueprintDsl::FBlueprintDslExpressionInput{ &Node, PinName, FDslForm(), false });
		TArray<FString> Warnings;
		FGraphDslError Error;
		if (!BlueprintDsl::LowerExpressionInputs(Graph, Inputs, TArray<FDslForm>(), Warnings, Error))
		{
			Diagnostics.AddError(Error, Context);
			return false;
		}
		Diagnostics.Warnings.Append(Warnings);
		return true;
	}

	FString OneLineOf(const FGraphDslError& Error)
	{
		FString Line = Error.Items.IsEmpty() ? FString(TEXT("it could not be read")) : Error.Items[0].Message;
		Line.ReplaceInline(TEXT("\r"), TEXT(" "));
		Line.ReplaceInline(TEXT("\n"), TEXT(" "));
		Line.TrimStartAndEndInline();
		return Line.Len() > 240 ? Line.Left(240) + TEXT("...") : Line;
	}

	FDslForm MakeOpaque(const FString& Kind, const FString& Reason)
	{
		return FDslForm::MakeList({ FDslForm::MakeSymbol(Heads::Opaque), FDslForm::MakeSymbol(Kind), FDslForm::MakeString(Reason) });
	}

	namespace
	{
		const UAnimBlueprint* ParentAnimBlueprintOf(const UAnimBlueprint& Blueprint)
		{
			return Blueprint.ParentClass != nullptr ? Cast<UAnimBlueprint>(Blueprint.ParentClass->ClassGeneratedBy) : nullptr;
		}

		// A state name is unique only inside its machine, so the path runs from the AnimGraph: AnimGraph/Locomotion/Idle/SequencePlayer_0.
		FString NodePathOf(const UAnimGraphNode_Base& Node)
		{
			FString Path = BindNameFor(&Node);
			for (const UEdGraph* Graph = Node.GetGraph(); Graph != nullptr;)
			{
				const UEdGraphNode* Owner = Cast<UEdGraphNode>(Graph->GetOuter());
				// A blend stack graph has an automatic name, so the node that holds it names it, as the blend stack entries do.
				const FString GraphName = Cast<UAnimGraphNode_BlendStack_Base>(Owner) != nullptr ? BindNameFor(Owner) : Graph->GetName();
				Path = GraphName + TEXT("/") + Path;
				Graph = Owner != nullptr ? Owner->GetGraph() : nullptr;
			}
			return Path;
		}
	}

	bool TryMakeInheritsForm(const UAnimBlueprint& Blueprint, FDslForm& OutForm)
	{
		const UAnimBlueprint* Parent = ParentAnimBlueprintOf(Blueprint);
		if (Parent == nullptr)
		{
			return false;
		}
		// An override names a node of the parent or of an ancestor of it.
		TMap<FGuid, const UAnimGraphNode_Base*> AncestorNodes;
		if (!Blueprint.ParentAssetOverrides.IsEmpty())
		{
			for (const UAnimBlueprint* Ancestor = Parent; Ancestor != nullptr; Ancestor = ParentAnimBlueprintOf(*Ancestor))
			{
				TArray<UAnimGraphNode_Base*> Nodes;
				FBlueprintEditorUtils::GetAllNodesOfClass(Ancestor, Nodes);
				for (const UAnimGraphNode_Base* AncestorNode : Nodes)
				{
					// The nearest ancestor wins when a guid repeats.
					if (!AncestorNodes.Contains(AncestorNode->NodeGuid))
					{
						AncestorNodes.Add(AncestorNode->NodeGuid, AncestorNode);
					}
				}
			}
		}
		TArray<FDslForm> Items;
		Items.Add(FDslForm::MakeSymbol(Heads::Inherits));
		Items.Add(FDslForm::MakeString(Parent->GetPathName()));
		for (const FAnimParentNodeAssetOverride& ParentOverride : Blueprint.ParentAssetOverrides)
		{
			const UAnimGraphNode_Base* const* Found = AncestorNodes.Find(ParentOverride.ParentNodeGuid);
			const FString NodeName = Found != nullptr ? NodePathOf(**Found) : ParentOverride.ParentNodeGuid.ToString();
			Items.Add(FDslForm::MakeList({ FDslForm::MakeSymbol(Heads::Override), FDslForm::MakeString(NodeName),
				FDslForm::MakeString(ParentOverride.NewAsset != nullptr ? ParentOverride.NewAsset->GetPathName() : FString()) }));
		}
		OutForm = FDslForm::MakeList(MoveTemp(Items));
		return true;
	}

	bool TryMakeBoundForm(const UAnimGraphNode_Base& Node, FName PinName, FDslForm& OutForm)
	{
		FAnimGraphNodePropertyBinding Binding;
		if (!FAnimGraphEditorUtils::GetPropertyBinding(Node, PinName, Binding) || !Binding.bIsBound || Binding.PropertyPath.IsEmpty())
		{
			return false;
		}
		FString Head = BoundFamily + FString::Join(Binding.PropertyPath, TEXT("."));
		if (!Binding.ContextId.IsNone())
		{
			Head += TEXT("@") + Binding.ContextId.ToString();
		}
		OutForm = FDslForm::MakeList({ FDslForm::MakeExternalName(Head) });
		return true;
	}

	bool TryReadBoundForm(const FDslForm& Form, TArray<FString>& OutPath, FName& OutContext)
	{
		if (Form.Kind != EDslFormKind::List || Form.Items.Num() != 1
			|| (Form.Items[0].Kind != EDslFormKind::Symbol && Form.Items[0].Kind != EDslFormKind::String)
			|| !Form.Items[0].StringValue.StartsWith(BoundFamily, ESearchCase::CaseSensitive))
		{
			return false;
		}
		FString PathText = Form.Items[0].StringValue.RightChop(FCString::Strlen(BoundFamily));
		FString ContextText;
		PathText.Split(TEXT("@"), &PathText, &ContextText, ESearchCase::CaseSensitive, ESearchDir::FromEnd);
		OutPath.Reset();
		PathText.ParseIntoArray(OutPath, TEXT("."), /*bCullEmpty*/ false);
		// A context that is too long to be a name is not read here. The form then goes on as an expression, which refuses it with a message.
		if (!IsNameLengthOk(ContextText))
		{
			return false;
		}
		OutContext = FName(*ContextText);
		return !OutPath.IsEmpty() && !OutPath.ContainsByPredicate([](const FString& Segment) { return Segment.IsEmpty(); });
	}

	UAnimBlueprint* OwningAnimBlueprint(const UObject* Object)
	{
		return Object != nullptr ? Object->GetTypedOuter<UAnimBlueprint>() : nullptr;
	}

	namespace
	{
		FString MachinePathOf(const UAnimationStateMachineGraph& Machine)
		{
			const UAnimGraphNode_StateMachineBase* Node = Cast<UAnimGraphNode_StateMachineBase>(Machine.GetOuter());
			const UEdGraph* AnimGraph = Node != nullptr ? Node->GetGraph() : nullptr;
			if (AnimGraph == nullptr)
			{
				return Machine.GetName();
			}
			// A state's graph holds the nested machine: the path continues from the machine that owns the state.
			if (const UAnimStateNode* State = Cast<UAnimStateNode>(AnimGraph->GetOuter()))
			{
				if (const UAnimationStateMachineGraph* Parent = Cast<UAnimationStateMachineGraph>(State->GetGraph()))
				{
					return FString::Printf(TEXT("%s/%s/%s"), *MachinePathOf(*Parent), *State->GetStateName(), *Machine.GetName());
				}
			}
			return AnimGraph->GetFName() == UEdGraphSchema_K2::GN_AnimGraph ? Machine.GetName()
				: FString::Printf(TEXT("%s/%s"), *AnimGraph->GetName(), *Machine.GetName());
		}

		void AddMachinesIn(UEdGraph* PoseGraph, const FString& ContainerName, TArray<FEntry>& OutMachines, TArray<FEntry>& OutStacks)
		{
			for (UEdGraphNode* Node : PoseGraph->Nodes)
			{
				// A blend stack or motion matching node holds a graph of its own, named by where the node is and what it is called.
				if (const UAnimGraphNode_BlendStack_Base* StackNode = Cast<UAnimGraphNode_BlendStack_Base>(Node))
				{
					for (UEdGraph* SubGraph : StackNode->GetSubGraphs())
					{
						if (SubGraph != nullptr && SubGraph->GetClass() == UAnimationBlendStackGraph::StaticClass())
						{
							FEntry Entry;
							Entry.Kind = EEntryKind::BlendStack;
							Entry.Name = ContainerName + TEXT("/") + BindNameFor(Node);
							Entry.Graph = SubGraph;
							OutStacks.Add(Entry);
							AddMachinesIn(SubGraph, Entry.Name, OutMachines, OutStacks);
						}
					}
					continue;
				}
				UAnimGraphNode_StateMachineBase* MachineNode = Cast<UAnimGraphNode_StateMachineBase>(Node);
				if (MachineNode == nullptr || MachineNode->EditorStateMachineGraph == nullptr)
				{
					continue;
				}
				UEdGraph* MachineGraph = MachineNode->EditorStateMachineGraph;
				FEntry Entry;
				Entry.Kind = EEntryKind::StateMachine;
				Entry.Name = MachinePathOf(*Cast<UAnimationStateMachineGraph>(MachineGraph));
				Entry.Graph = MachineGraph;
				const FString MachinePath = Entry.Name;
				OutMachines.Add(MoveTemp(Entry));

				// A state's graph can hold machines and blend stacks of its own.
				for (UEdGraphNode* MachineChild : MachineGraph->Nodes)
				{
					if (const UAnimStateNode* StateNode = Cast<UAnimStateNode>(MachineChild))
					{
						if (StateNode->BoundGraph != nullptr)
						{
							AddMachinesIn(StateNode->BoundGraph, MachinePath + TEXT("/") + StateNode->GetStateName(), OutMachines, OutStacks);
						}
					}
				}
			}
		}
	}

	TArray<FEntry> CollectEntries(UAnimBlueprint* Blueprint)
	{
		TArray<FEntry> AnimGraphs;
		TArray<FEntry> Machines;
		TArray<FEntry> Stacks;
		if (Blueprint == nullptr)
		{
			return AnimGraphs;
		}
		// An animation layer an interface declares is implemented in a graph the interface description holds, not in FunctionGraphs.
		TArray<UEdGraph*> LayerGraphs;
		for (const FBPInterfaceDescription& Interface : Blueprint->ImplementedInterfaces)
		{
			LayerGraphs.Append(Interface.Graphs);
		}
		TArray<UEdGraph*> Candidates = Blueprint->FunctionGraphs;
		Candidates.Append(LayerGraphs);
		for (UEdGraph* Graph : Candidates)
		{
			if (Graph == nullptr || Graph->GetClass() != UAnimationGraph::StaticClass())
			{
				continue;
			}
			FEntry Entry;
			Entry.Kind = EEntryKind::AnimGraph;
			Entry.Name = Graph->GetName();
			Entry.Graph = Graph;
			AnimGraphs.Add(MoveTemp(Entry));
			AddMachinesIn(Graph, Graph->GetName(), Machines, Stacks);
		}
		const auto ByName = [](const FEntry& A, const FEntry& B) { return A.Name < B.Name; };
		AnimGraphs.Sort(ByName);
		Machines.Sort(ByName);
		Stacks.Sort(ByName);
		AnimGraphs.Append(MoveTemp(Machines));
		AnimGraphs.Append(MoveTemp(Stacks));
		return AnimGraphs;
	}

	const FEntry* FindEntry(const TArray<FEntry>& Entries, const FString& Name)
	{
		return Entries.FindByPredicate([&Name](const FEntry& Entry)
		{
			return Entry.Name.Equals(Name, ESearchCase::IgnoreCase);
		});
	}

	FString BindNameFor(const UEdGraphNode* Node)
	{
		FString Name = Node->GetName();
		if (Name.RemoveFromStart(AnimNodeObjectPrefix))
		{
			return Name;
		}
		Name.RemoveFromStart(K2NodeObjectPrefix);
		return Name;
	}

	FString ObjectNameForBind(const FString& BindName, const UClass* NodeClass)
	{
		const bool bIsAnimNode = NodeClass != nullptr && NodeClass->IsChildOf(UAnimGraphNode_Base::StaticClass());
		return FString(bIsAnimNode ? AnimNodeObjectPrefix : K2NodeObjectPrefix) + BindName;
	}

	FString NodeTypeNameFor(const UClass* NodeClass)
	{
		FString Name = NodeClass->GetName();
		if (Name.RemoveFromStart(AnimNodeObjectPrefix))
		{
			return Name;
		}
		// The lookup tries AnimGraphNode_ plus this name first, so a class that has no prefix is reached by its name only when no prefixed class shares it.
		// Otherwise the path is the only spelling that finds it.
		return FindAnimNodeClass(Name) == NodeClass ? Name : NodeClass->GetPathName();
	}

	UClass* FindAnimNodeClass(const FString& TypeName)
	{
		const auto IsUsableNodeClass = [](const UClass* Class)
		{
			return Class->IsChildOf(UAnimGraphNode_Base::StaticClass())
				&& !Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists);
		};
		if (TypeName.Contains(TEXT(".")))
		{
			UClass* PathClass = FindObject<UClass>(nullptr, *TypeName);
			return PathClass != nullptr && IsUsableNodeClass(PathClass) ? PathClass : nullptr;
		}
		const FString PrefixedName = TypeName.StartsWith(AnimNodeObjectPrefix, ESearchCase::CaseSensitive)
			? TypeName
			: FString(AnimNodeObjectPrefix) + TypeName;
		UClass* ExactNameClass = nullptr;
		for (TObjectIterator<UClass> It; It; ++It)
		{
			UClass* Class = *It;
			if (!IsUsableNodeClass(Class))
			{
				continue;
			}
			const FString ClassName = Class->GetName();
			if (ClassName.Equals(PrefixedName, ESearchCase::CaseSensitive))
			{
				return Class;
			}
			if (ExactNameClass == nullptr && ClassName.Equals(TypeName, ESearchCase::CaseSensitive))
			{
				ExactNameClass = Class;
			}
		}
		return ExactNameClass;
	}

	TArray<FString> ListAnimNodeTypeNames()
	{
		TArray<FString> Names;
		for (TObjectIterator<UClass> It; It; ++It)
		{
			const UClass* Class = *It;
			if (Class->IsChildOf(UAnimGraphNode_Base::StaticClass())
				&& !Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
			{
				Names.Add(NodeTypeNameFor(Class));
			}
		}
		Names.Sort();
		return Names;
	}

	bool IsPosePin(const UEdGraphPin* Pin)
	{
		if (Pin == nullptr || Pin->PinType.PinCategory != TEXT("struct"))
		{
			return false;
		}
		const UScriptStruct* Struct = Cast<UScriptStruct>(Pin->PinType.PinSubCategoryObject.Get());
		return Struct != nullptr && Struct->IsChildOf(FPoseLinkBase::StaticStruct());
	}

	bool ExtractNodeMeta(const FDslForm& CallForm, const FDslForm* BindForm, FNodeMeta& OutMeta,
		FDiagnostics& Diagnostics, const FString& Context)
	{
		static const TArray<FString> Supported = { TEXT("pos"), TEXT("pinned") };
		bool bOk = true;
		for (int32 Index = 0; Index + 1 < CallForm.Items.Num(); ++Index)
		{
			const FDslForm& Item = CallForm.Items[Index];
			if (!Item.IsMetaKeyword())
			{
				continue;
			}
			Meta::FDslMetaValue Value;
			FString Issue;
			switch (Meta::ExtractPair(Item.MetaName(), CallForm.Items[Index + 1], TConstArrayView<Meta::FDslMetaKeywordDesc>(), Supported, Value, Issue))
			{
			case Meta::EDslMetaExtract::Applied:
				if (Value.Is(Meta::PosToken))
				{
					OutMeta.bHasPos = true;
					OutMeta.Pos = Value.Pos;
				}
				else if (Value.Is(Meta::PinnedToken))
				{
					OutMeta.bHasPinned = true;
					OutMeta.bPinned = Value.bFlag;
				}
				break;
			case Meta::EDslMetaExtract::Ignored:
				Diagnostics.Warnings.Add(FString::Printf(TEXT("%s: %s"), *Context, *Issue));
				break;
			case Meta::EDslMetaExtract::Error:
				Diagnostics.Add(ErrorCodes::MalformedMeta, EGraphDslErrorKind::BadArgs, Issue, Context, Item.Line);
				bOk = false;
				break;
			}
			++Index;
		}
		OutMeta.Note = Refs::ResolveNodeNote(&CallForm, BindForm);
		return bOk;
	}

	void ApplyNodeMeta(UEdGraphNode* Node, const FNodeMeta& Meta)
	{
		if (Meta.bHasPos)
		{
			Node->NodePosX = Meta.Pos.X;
			Node->NodePosY = Meta.Pos.Y;
		}
		Node->NodeComment = Meta.Note;
		if (!Meta.Note.IsEmpty())
		{
			Node->bCommentBubbleVisible = true;
		}
		Node->bCommentBubblePinned = Meta.bHasPinned && Meta.bPinned;
	}

	void AppendNodeMeta(const UEdGraphNode* Node, TArray<FDslForm>& InOutItems)
	{
		Meta::AppendPos(InOutItems, FIntPoint(Node->NodePosX, Node->NodePosY));
		if (Node->bCommentBubblePinned && !Node->NodeComment.IsEmpty())
		{
			Meta::AppendPinned(InOutItems);
		}
	}

	void ApplyNodeNote(const UEdGraphNode* Node, FDslForm& InOutBindForm)
	{
		if (!Node->NodeComment.IsEmpty())
		{
			InOutBindForm.TrailingComment = Refs::EncodeNoteText(Node->NodeComment);
		}
	}
}
