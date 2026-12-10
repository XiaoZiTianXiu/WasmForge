// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimBlueprintDslStateMachine.h"

#include "AnimBlueprintDslComments.h"
#include "AnimBlueprintDslErrorCodes.h"
#include "AnimBlueprintDslGraphUtil.h"
#include "AnimBlueprintDslRules.h"
#include "AnimBlueprintDslAnimGraph.h"
#include "AnimBlueprintDslProps.h"
#include "Animation/AnimBlueprint.h"
#include "AnimStateAliasNode.h"
#include "AnimStateConduitNode.h"
#include "AnimStateEntryNode.h"
#include "AnimStateNode.h"
#include "AnimStateTransitionNode.h"
#include "AnimationStateMachineGraph.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphNode_Comment.h"
#include "GraphDsl/DslFormArgs.h"
#include "GraphDsl/DslFormatter.h"
#include "GraphDsl/DslNames.h"
#include "GraphDsl/DslValueForms.h"
#include "GraphDsl/GraphDslLowerKit.h"
#include "Kismet2/BlueprintEditorUtils.h"

namespace UE::GraphDsl::AnimBlueprintDsl
{
	namespace
	{
		constexpr const TCHAR* ConduitHead = TEXT("conduit");
		constexpr const TCHAR* AliasHead = TEXT("alias");
		constexpr const TCHAR* OfHead = TEXT("of");
		constexpr const TCHAR* SharedRulesKeyword = TEXT("SharedRules");
		constexpr const TCHAR* SharedCrossfadeKeyword = TEXT("SharedCrossfade");

		// The nodes of a rule graph have no names in the text, so a box there holds its place and size and names no members.
		FString NoMemberNames(const UEdGraphNode*)
		{
			return FString();
		}
		UEdGraphNode* NoMember(const FString&)
		{
			return nullptr;
		}

		// The property codec has no spelling for event payloads, so they stay at their defaults.
		const TSet<FName>& StateSkippedProperties()
		{
			static const TSet<FName> Skipped = { FName(TEXT("StateEntered")), FName(TEXT("StateLeft")), FName(TEXT("StateFullyBlended")) };
			return Skipped;
		}

		const TSet<FName>& TransitionSkippedProperties()
		{
			// LogicType is the editor's to change: it makes or removes the custom blend graph, which a property write does not.
			static const TSet<FName> Skipped = { FName(TEXT("TransitionStart")), FName(TEXT("TransitionEnd")), FName(TEXT("TransitionInterrupt")), FName(TEXT("LogicType")) };
			return Skipped;
		}

		Props::FPropertyTarget ObjectTarget(UObject* Object)
		{
			Props::FPropertyTarget Target;
			Target.Struct = Object->GetClass();
			Target.Instance = Object;
			Target.Defaults = Object->GetClass()->GetDefaultObject();
			Target.Owner = Object;
			return Target;
		}

		FString StateNameOf(const UAnimStateNodeBase* Node)
		{
			return Node != nullptr ? Node->GetStateName() : FString();
		}

		// States and conduits are the nodes a transition can connect.
		bool IsStateLike(const UEdGraphNode* Node)
		{
			return Node->IsA<UAnimStateNode>() || Node->IsA<UAnimStateConduitNode>() || Node->IsA<UAnimStateAliasNode>();
		}
	}

	bool RaiseStateMachine(const FEntry& Entry, FDslForm& OutForm, FDiagnostics& Diagnostics)
	{
		UAnimationStateMachineGraph* Machine = Cast<UAnimationStateMachineGraph>(Entry.Graph);
		const FString Context = Entry.Name;
		if (Machine == nullptr)
		{
			Diagnostics.Add(ErrorCodes::MalformedGraph, EGraphDslErrorKind::Internal, TEXT("not a state machine graph."), Context);
			return false;
		}

		TArray<UAnimStateNode*> States;
		TArray<UAnimStateConduitNode*> Conduits;
		TArray<UAnimStateAliasNode*> Aliases;
		TArray<UAnimStateTransitionNode*> Transitions;
		UAnimStateEntryNode* EntryNode = nullptr;
		for (UEdGraphNode* Node : Machine->Nodes)
		{
			if (UAnimStateNode* State = Cast<UAnimStateNode>(Node))
			{
				States.Add(State);
			}
			else if (UAnimStateAliasNode* Alias = Cast<UAnimStateAliasNode>(Node))
			{
				Aliases.Add(Alias);
			}
			else if (UAnimStateConduitNode* Conduit = Cast<UAnimStateConduitNode>(Node))
			{
				Conduits.Add(Conduit);
			}
			else if (UAnimStateTransitionNode* Transition = Cast<UAnimStateTransitionNode>(Node))
			{
				Transitions.Add(Transition);
			}
			else if (UAnimStateEntryNode* Entered = Cast<UAnimStateEntryNode>(Node))
			{
				EntryNode = Entered;
			}
			else if (!Node->IsA<UEdGraphNode_Comment>())
			{
				Diagnostics.Add(ErrorCodes::UnsupportedNode, EGraphDslErrorKind::Internal,
					FString::Printf(TEXT("node '%s' (%s) is not a state, conduit, alias or transition, so the dialect cannot spell it."),
						*Node->GetName(), *Node->GetClass()->GetName()), Context);
			}
		}
		States.Sort([](const UAnimStateNode& A, const UAnimStateNode& B) { return A.GetStateName() < B.GetStateName(); });
		Aliases.Sort([](const UAnimStateAliasNode& A, const UAnimStateAliasNode& B) { return A.GetStateName() < B.GetStateName(); });
		Conduits.Sort([](const UAnimStateConduitNode& A, const UAnimStateConduitNode& B) { return A.GetStateName() < B.GetStateName(); });
		Transitions.Sort([](const UAnimStateTransitionNode& A, const UAnimStateTransitionNode& B)
		{
			const FString FromA = StateNameOf(A.GetPreviousState());
			const FString FromB = StateNameOf(B.GetPreviousState());
			if (FromA != FromB)
			{
				return FromA < FromB;
			}
			const FString ToA = StateNameOf(A.GetNextState());
			const FString ToB = StateNameOf(B.GetNextState());
			if (ToA != ToB)
			{
				return ToA < ToB;
			}
			if (A.PriorityOrder != B.PriorityOrder)
			{
				return A.PriorityOrder < B.PriorityOrder;
			}
			return A.GetName() < B.GetName();
		});

		TArray<FDslForm> Items;
		Items.Add(FDslForm::MakeSymbol(Heads::StateMachine));
		Items.Add(Values::GraphName(Entry.Name));

		if (EntryNode != nullptr && EntryNode->GetOutputPin() != nullptr && EntryNode->GetOutputPin()->LinkedTo.Num() == 1)
		{
			if (const UAnimStateNodeBase* First = Cast<UAnimStateNodeBase>(EntryNode->GetOutputPin()->LinkedTo[0]->GetOwningNode()))
			{
				Items.Add(FDslForm::MakeList({ FDslForm::MakeSymbol(Heads::Entry), Values::GraphName(First->GetStateName()) }));
			}
		}

		for (UAnimStateNode* State : States)
		{
			const FString StateContext = Context + TEXT("/") + State->GetStateName();
			TArray<FDslForm> StateItems;
			StateItems.Add(FDslForm::MakeSymbol(Heads::State));
			StateItems.Add(Values::GraphName(State->GetStateName()));
			Props::Read(ObjectTarget(State), StateSkippedProperties(), StateItems, Diagnostics, StateContext);
			AppendNodeMeta(State, StateItems);
			if (State->BoundGraph != nullptr)
			{
				TArray<FDslForm> Body;
				RaiseAnimGraph(State->BoundGraph, Body, Diagnostics);
				StateItems.Append(MoveTemp(Body));
			}
			FDslForm StateForm = FDslForm::MakeList(MoveTemp(StateItems));
			StampNodeId(StateForm, *State);
			ApplyNodeNote(State, StateForm);
			Items.Add(MoveTemp(StateForm));
		}

		for (UAnimStateConduitNode* Conduit : Conduits)
		{
			TArray<FDslForm> ConduitItems;
			ConduitItems.Add(FDslForm::MakeSymbol(ConduitHead));
			ConduitItems.Add(Values::GraphName(Conduit->GetStateName()));
			AppendNodeMeta(Conduit, ConduitItems);
			FDslForm RuleForm;
			RaiseRule(*Conduit, RuleForm);
			ConduitItems.Add(MoveTemp(RuleForm));
			if (Conduit->BoundGraph != nullptr)
			{
				RaiseComments(Conduit->BoundGraph, NoMemberNames, ConduitItems, Diagnostics);
			}
			FDslForm ConduitForm = FDslForm::MakeList(MoveTemp(ConduitItems));
			StampNodeId(ConduitForm, *Conduit);
			ApplyNodeNote(Conduit, ConduitForm);
			Items.Add(MoveTemp(ConduitForm));
		}

		for (UAnimStateAliasNode* Alias : Aliases)
		{
			const FString AliasContext = Context + TEXT("/") + Alias->GetStateName();
			TArray<FDslForm> AliasItems;
			AliasItems.Add(FDslForm::MakeSymbol(AliasHead));
			AliasItems.Add(Values::GraphName(Alias->GetStateName()));
			Props::Read(ObjectTarget(Alias), StateSkippedProperties(), AliasItems, Diagnostics, AliasContext);
			AppendNodeMeta(Alias, AliasItems);
			TArray<FString> AliasedNames;
			for (const TWeakObjectPtr<UAnimStateNodeBase>& Aliased : Alias->GetAliasedStates())
			{
				if (const UAnimStateNodeBase* Target = Aliased.Get())
				{
					AliasedNames.Add(Target->GetStateName());
				}
			}
			AliasedNames.Sort();
			if (!AliasedNames.IsEmpty())
			{
				TArray<FDslForm> OfItems;
				OfItems.Add(FDslForm::MakeSymbol(OfHead));
				for (const FString& Name : AliasedNames)
				{
					OfItems.Add(Values::GraphName(Name));
				}
				AliasItems.Add(FDslForm::MakeList(MoveTemp(OfItems)));
			}
			FDslForm AliasForm = FDslForm::MakeList(MoveTemp(AliasItems));
			StampNodeId(AliasForm, *Alias);
			ApplyNodeNote(Alias, AliasForm);
			Items.Add(MoveTemp(AliasForm));
		}
		for (UAnimStateTransitionNode* Transition : Transitions)
		{
			const UAnimStateNodeBase* From = Transition->GetPreviousState();
			const UAnimStateNodeBase* To = Transition->GetNextState();
			const FString TransitionContext = FString::Printf(TEXT("%s/%s->%s"), *Context, *StateNameOf(From), *StateNameOf(To));
			if (From == nullptr || To == nullptr)
			{
				Diagnostics.Add(ErrorCodes::MalformedGraph, EGraphDslErrorKind::Internal,
					TEXT("a transition is not connected to two states."), TransitionContext);
				continue;
			}
			TArray<FDslForm> TransitionItems;
			TransitionItems.Add(FDslForm::MakeSymbol(Heads::Transition));
			TransitionItems.Add(Values::GraphName(From->GetStateName()));
			TransitionItems.Add(Values::GraphName(To->GetStateName()));
			Props::Read(ObjectTarget(Transition), TransitionSkippedProperties(), TransitionItems, Diagnostics, TransitionContext);
			if (Transition->bSharedRules && !Transition->SharedRulesName.IsEmpty())
			{
				// The rule is the graph of every transition that shares it, so the name says which ones those are.
				TransitionItems.Add(Values::KeywordName(SharedRulesKeyword));
				TransitionItems.Add(FDslForm::MakeString(Transition->SharedRulesName));
			}
			if (Transition->bSharedCrossfade)
			{
				// The settings read as for any transition. The name only records that the editor shares them.
				TransitionItems.Add(Values::KeywordName(SharedCrossfadeKeyword));
				TransitionItems.Add(FDslForm::MakeString(Transition->SharedCrossfadeName));
			}
			AppendNodeMeta(Transition, TransitionItems);
			FDslForm RuleForm;
			RaiseRule(*Transition, RuleForm);
			TransitionItems.Add(MoveTemp(RuleForm));
			if (Transition->BoundGraph != nullptr)
			{
				RaiseComments(Transition->BoundGraph, NoMemberNames, TransitionItems, Diagnostics);
			}
			FDslForm TransitionForm = FDslForm::MakeList(MoveTemp(TransitionItems));
			StampNodeId(TransitionForm, *Transition);
			ApplyNodeNote(Transition, TransitionForm);
			Items.Add(MoveTemp(TransitionForm));
		}

		RaiseComments(Machine, [](const UEdGraphNode* Node) { return IsStateLike(Node) ? CastChecked<UAnimStateNodeBase>(Node)->GetStateName() : FString(); }, Items, Diagnostics);

		if (Diagnostics.HasErrors())
		{
			return false;
		}
		OutForm = FDslForm::MakeList(MoveTemp(Items));
		return true;
	}

	namespace
	{
		struct FStateSpec
		{
			FString Name;
			bool bConduit = false;
			bool bAlias = false;
			// The states an alias stands for.
			TArray<FString> AliasOf;
			const FDslForm* Form = nullptr;
			TArray<Props::FKeywordPair> Pairs;
			TArray<const FDslForm*> Children;
			FNodeMeta Meta;
			UAnimStateNodeBase* Node = nullptr;
		};

		struct FTransitionSpec
		{
			FString From;
			FString To;
			const FDslForm* Form = nullptr;
			TArray<Props::FKeywordPair> Pairs;
			const FDslForm* Rule = nullptr;
			// The name the transition shares its rule under; empty when it does not share it.
			FString SharedName;
			// Set when the text says the transition shares its crossfade settings, with the name it shares them under.
			bool bSharedCrossfade = false;
			FString SharedCrossfadeName;
			// The boxes round the rule.
			TArray<const FDslForm*> Comments;
			FNodeMeta Meta;
			UAnimStateTransitionNode* Node = nullptr;
		};

		template <typename TNode>
		TNode* CreateMachineNode(UAnimationStateMachineGraph* Machine)
		{
			TNode* Node = NewObject<TNode>(Machine, NAME_None, RF_Transactional);
			Machine->AddNode(Node, /*bFromUI*/ false, /*bSelectNewNode*/ false);
			Node->CreateNewGuid();
			Node->PostPlacedNewNode();
			Node->AllocateDefaultPins();
			return Node;
		}

		// Transitions drawn between two nodes sit between them, as the editor places a new one.
		void PlaceBetween(UAnimStateTransitionNode* Transition, const UAnimStateNodeBase* From, const UAnimStateNodeBase* To)
		{
			Transition->NodePosX = (From->NodePosX + To->NodePosX) / 2;
			Transition->NodePosY = (From->NodePosY + To->NodePosY) / 2;
		}

		bool ParseStateMachineForm(const FDslForm& Form, const FString& Context, FString& OutEntryName,
			TArray<FStateSpec>& OutStates, TArray<FTransitionSpec>& OutTransitions, TArray<const FDslForm*>& OutComments, FDiagnostics& Diagnostics)
		{
			bool bHasEntry = false;
			TSet<FString> LoweredNames;
			for (int32 Index = 2; Index < Form.Items.Num(); ++Index)
			{
				const FDslForm& Item = Form.Items[Index];
				const FString Head = Item.Head();
				if (Item.Kind != EDslFormKind::List || Head.IsEmpty())
				{
					Diagnostics.Add(ErrorCodes::MalformedForm, EGraphDslErrorKind::UnknownHead,
						FString::Printf(TEXT("expected (entry ...), (state ...), (conduit ...) or (transition ...), found %s."), *DescribeForm(Item)),
						Context, Item.Line);
					continue;
				}
				if (IsCommentForm(Item))
				{
					OutComments.Add(&Item);
				}
				else if (Head == Heads::Entry)
				{
					if (bHasEntry || Item.Items.Num() != 2 || !Forms::TryNameText(Item.Items[1], OutEntryName))
					{
						Diagnostics.Add(ErrorCodes::MalformedForm, EGraphDslErrorKind::BadArgs,
							TEXT("a state machine has exactly one (entry `StateName`)."), Context, Item.Line);
						continue;
					}
					bHasEntry = true;
				}
				else if (Head == Heads::State || Head == ConduitHead || Head == AliasHead)
				{
					FStateSpec Spec;
					Spec.Form = &Item;
					Spec.bConduit = Head == ConduitHead;
					Spec.bAlias = Head == AliasHead;
					if (Item.Items.Num() < 2 || !Forms::TryNameText(Item.Items[1], Spec.Name) || Spec.Name.IsEmpty())
					{
						Diagnostics.Add(ErrorCodes::MissingDocumentName, EGraphDslErrorKind::BadArgs,
							FString::Printf(TEXT("(%s ...) needs a name."), *Head), Context, Item.Line);
						continue;
					}
					// The graph of the state takes its name.
					if (!CheckNameLength(Spec.Name, 0, TEXT("a state name"), Diagnostics, Context, Item.Line))
					{
						continue;
					}
					if (LoweredNames.Contains(Spec.Name.ToLower()))
					{
						Diagnostics.Add(ErrorCodes::DuplicateState, EGraphDslErrorKind::BadArgs,
							FString::Printf(TEXT("state or conduit '%s' appears more than once (names compare case-insensitively)."), *Spec.Name),
							Context, Item.Line);
						continue;
					}
					LoweredNames.Add(Spec.Name.ToLower());
					const FString SpecContext = Context + TEXT("/") + Spec.Name;
					if (Props::ParseKeywordPairs(Item, 2, Spec.Pairs, Diagnostics, SpecContext, &Spec.Children)
						&& ExtractNodeMeta(Item, &Item, Spec.Meta, Diagnostics, SpecContext))
					{
						if (Spec.bAlias)
						{
							for (const FDslForm* Child : Spec.Children)
							{
								if (Child->Head() != OfHead)
								{
									Diagnostics.Add(ErrorCodes::MalformedForm, EGraphDslErrorKind::BadArgs,
										FString::Printf(TEXT("an alias takes (of `State` ...), found %s."), *DescribeForm(*Child)), SpecContext, Child->Line);
									continue;
								}
								for (int32 ItemIndex = 1; ItemIndex < Child->Items.Num(); ++ItemIndex)
								{
									FString Target;
									if (Forms::TryNameText(Child->Items[ItemIndex], Target))
									{
										Spec.AliasOf.Add(Target);
									}
								}
							}
						}
						OutStates.Add(MoveTemp(Spec));
					}
				}
				else if (Head == Heads::Transition)
				{
					FTransitionSpec Spec;
					Spec.Form = &Item;
					if (Item.Items.Num() < 3 || !Forms::TryNameText(Item.Items[1], Spec.From) || !Forms::TryNameText(Item.Items[2], Spec.To))
					{
						Diagnostics.Add(ErrorCodes::MalformedForm, EGraphDslErrorKind::BadArgs,
							TEXT("expected (transition `From` `To` ... (rule expression))."), Context, Item.Line);
						continue;
					}
					const FString SpecContext = FString::Printf(TEXT("%s/%s->%s"), *Context, *Spec.From, *Spec.To);
					TArray<const FDslForm*> Children;
					if (!Props::ParseKeywordPairs(Item, 3, Spec.Pairs, Diagnostics, SpecContext, &Children)
						|| !ExtractNodeMeta(Item, &Item, Spec.Meta, Diagnostics, SpecContext))
					{
						continue;
					}
					for (const FDslForm* Child : Children)
					{
						if (Child->Head() == Heads::Rule && Spec.Rule == nullptr)
						{
							Spec.Rule = Child;
						}
						else if (IsCommentForm(*Child))
						{
							Spec.Comments.Add(Child);
						}
						else
						{
							Diagnostics.Add(ErrorCodes::MalformedForm, EGraphDslErrorKind::BadArgs,
								FString::Printf(TEXT("a transition takes one (rule expression) and (comment ...) boxes, found %s."), *DescribeForm(*Child)), SpecContext, Child->Line);
						}
					}
					if (Spec.Rule == nullptr)
					{
						Diagnostics.Add(ErrorCodes::MissingRule, EGraphDslErrorKind::BadArgs,
							TEXT("a transition needs a (rule expression), for example (rule (> (`self.Speed`) 5.0))."), SpecContext, Item.Line);
						continue;
					}
					for (int32 PairIndex = Spec.Pairs.Num() - 1; PairIndex >= 0; --PairIndex)
					{
						if (Spec.Pairs[PairIndex].Key == SharedRulesKeyword)
						{
							Forms::TryNameText(*Spec.Pairs[PairIndex].Value, Spec.SharedName);
							Spec.Pairs.RemoveAt(PairIndex);
						}
						else if (Spec.Pairs[PairIndex].Key == SharedCrossfadeKeyword)
						{
							Spec.bSharedCrossfade = true;
							Forms::TryNameText(*Spec.Pairs[PairIndex].Value, Spec.SharedCrossfadeName);
							Spec.Pairs.RemoveAt(PairIndex);
						}
					}
					OutTransitions.Add(MoveTemp(Spec));
				}
				else
				{
					Diagnostics.Add(ErrorCodes::MalformedForm, EGraphDslErrorKind::UnknownHead,
						FString::Printf(TEXT("'%s' is not a state machine form. Use entry, state, conduit or transition."), *Head), Context, Item.Line);
				}
			}
			return !Diagnostics.HasErrors();
		}
	}

	bool LowerStateMachine(const FEntry& Entry, const FDslForm& Form, FDiagnostics& Diagnostics)
	{
		UAnimationStateMachineGraph* Machine = Cast<UAnimationStateMachineGraph>(Entry.Graph);
		UAnimBlueprint* Blueprint = OwningAnimBlueprint(Entry.Graph);
		const FString Context = Entry.Name;
		if (Machine == nullptr || Blueprint == nullptr)
		{
			Diagnostics.Add(ErrorCodes::MalformedGraph, EGraphDslErrorKind::Internal, TEXT("not a state machine graph."), Context);
			return false;
		}

		FString EntryName;
		TArray<FStateSpec> StateSpecs;
		TArray<FTransitionSpec> TransitionSpecs;
		TArray<const FDslForm*> CommentForms;
		if (!ParseStateMachineForm(Form, Context, EntryName, StateSpecs, TransitionSpecs, CommentForms, Diagnostics))
		{
			return false;
		}

		TMap<FString, const FStateSpec*> SpecsByLowerName;
		for (const FStateSpec& Spec : StateSpecs)
		{
			SpecsByLowerName.Add(Spec.Name.ToLower(), &Spec);
		}
		const auto FindSpec = [&SpecsByLowerName](const FString& Name) -> const FStateSpec*
		{
			const FStateSpec* const* Found = SpecsByLowerName.Find(Name.ToLower());
			return Found != nullptr ? *Found : nullptr;
		};
		for (const FTransitionSpec& Spec : TransitionSpecs)
		{
			for (const FString* Name : { &Spec.From, &Spec.To })
			{
				if (FindSpec(*Name) == nullptr)
				{
					TArray<FString> Known;
					for (const FStateSpec& State : StateSpecs)
					{
						Known.Add(State.Name);
					}
					Diagnostics.Add(ErrorCodes::UnknownState, EGraphDslErrorKind::UnresolvedTypes,
						FString::Printf(TEXT("transition %s -> %s names '%s', which is not a state or conduit of this machine. Defined: %s"),
							*Spec.From, *Spec.To, **Name, *NameListText(Known)), Context, Spec.Form->Line);
				}
			}
		}
		for (const FStateSpec& Spec : StateSpecs)
		{
			for (const FString& Target : Spec.AliasOf)
			{
				const FStateSpec* TargetSpec = FindSpec(Target);
				if (TargetSpec == nullptr || TargetSpec->bAlias)
				{
					Diagnostics.Add(ErrorCodes::UnknownState, EGraphDslErrorKind::UnresolvedTypes,
						FString::Printf(TEXT("alias '%s' names '%s', which is not a state or conduit of this machine."), *Spec.Name, *Target), Context, Spec.Form->Line);
				}
			}
		}
		if (!EntryName.IsEmpty() && FindSpec(EntryName) == nullptr)
		{
			Diagnostics.Add(ErrorCodes::UnknownState, EGraphDslErrorKind::UnresolvedTypes,
				FString::Printf(TEXT("(entry `%s`) names a state that is not defined in this machine."), *EntryName), Context);
		}
		if (Diagnostics.HasErrors())
		{
			return false;
		}

		Machine->Modify();

		TArray<UAnimStateNodeBase*> ExistingStates;
		TArray<UAnimStateTransitionNode*> ExistingTransitions;
		for (UEdGraphNode* Node : Machine->Nodes)
		{
			if (IsStateLike(Node))
			{
				ExistingStates.Add(CastChecked<UAnimStateNodeBase>(Node));
			}
			else if (UAnimStateTransitionNode* Transition = Cast<UAnimStateTransitionNode>(Node))
			{
				ExistingTransitions.Add(Transition);
			}
		}
		TSet<UAnimStateNodeBase*> ClaimedStates;
		for (FStateSpec& Spec : StateSpecs)
		{
			for (UAnimStateNodeBase* Existing : ExistingStates)
			{
				const bool bSameKind = Spec.bConduit == Existing->IsA<UAnimStateConduitNode>() && Spec.bAlias == Existing->IsA<UAnimStateAliasNode>();
				if (!ClaimedStates.Contains(Existing) && bSameKind && Existing->GetStateName().Equals(Spec.Name, ESearchCase::IgnoreCase))
				{
					Spec.Node = Existing;
					ClaimedStates.Add(Existing);
					break;
				}
			}
		}

		// Remove what the text dropped, with the transitions that touch it.
		TSet<UAnimStateNodeBase*> RemovedStates;
		for (UAnimStateNodeBase* Existing : ExistingStates)
		{
			if (!ClaimedStates.Contains(Existing))
			{
				RemovedStates.Add(Existing);
			}
		}
		TSet<UAnimStateTransitionNode*> ClaimedTransitions;
		for (FTransitionSpec& Spec : TransitionSpecs)
		{
			// The k-th written transition of a pair takes the k-th existing one by priority.
			TArray<UAnimStateTransitionNode*> Candidates;
			for (UAnimStateTransitionNode* Existing : ExistingTransitions)
			{
				const UAnimStateNodeBase* From = Existing->GetPreviousState();
				const UAnimStateNodeBase* To = Existing->GetNextState();
				if (!ClaimedTransitions.Contains(Existing) && From != nullptr && To != nullptr
					&& From->GetStateName().Equals(Spec.From, ESearchCase::IgnoreCase) && To->GetStateName().Equals(Spec.To, ESearchCase::IgnoreCase)
					&& !RemovedStates.Contains(const_cast<UAnimStateNodeBase*>(From)) && !RemovedStates.Contains(const_cast<UAnimStateNodeBase*>(To)))
				{
					Candidates.Add(Existing);
				}
			}
			Candidates.Sort([](const UAnimStateTransitionNode& A, const UAnimStateTransitionNode& B)
			{
				return A.PriorityOrder != B.PriorityOrder ? A.PriorityOrder < B.PriorityOrder : A.GetName() < B.GetName();
			});
			if (!Candidates.IsEmpty())
			{
				Spec.Node = Candidates[0];
				ClaimedTransitions.Add(Candidates[0]);
			}
		}
		for (UAnimStateTransitionNode* Existing : ExistingTransitions)
		{
			if (!ClaimedTransitions.Contains(Existing))
			{
				// A rule graph belongs to the node that made it. A transition that shares it must keep it in the Blueprint when that node goes.
				if (Existing->BoundGraph != nullptr && Existing->BoundGraph->GetOuter() == Existing)
				{
					for (UAnimStateTransitionNode* Sharer : ClaimedTransitions)
					{
						if (Sharer->BoundGraph == Existing->BoundGraph)
						{
							Existing->BoundGraph->Rename(nullptr, Sharer, REN_DontCreateRedirectors);
							break;
						}
					}
				}
				DestroyGraphNode(Existing);
			}
		}
		for (UAnimStateNodeBase* Removed : RemovedStates)
		{
			DestroyGraphNode(Removed);
		}

		// Create the states the text adds, laid out on a grid unless the text places them.
		int32 NewStateIndex = 0;
		for (FStateSpec& Spec : StateSpecs)
		{
			if (Spec.Node != nullptr)
			{
				continue;
			}
			UAnimStateNodeBase* Created = Spec.bAlias
				? static_cast<UAnimStateNodeBase*>(CreateMachineNode<UAnimStateAliasNode>(Machine))
				: Spec.bConduit
				? static_cast<UAnimStateNodeBase*>(CreateMachineNode<UAnimStateConduitNode>(Machine))
				: static_cast<UAnimStateNodeBase*>(CreateMachineNode<UAnimStateNode>(Machine));
			if (UEdGraph* BoundGraph = Created->GetBoundGraph())
			{
				FBlueprintEditorUtils::RenameGraph(BoundGraph, Spec.Name);
			}
			if (UAnimStateAliasNode* NewAlias = Cast<UAnimStateAliasNode>(Created))
			{
				NewAlias->StateAliasName = Spec.Name;
			}
			Spec.Node = Created;
			Created->NodePosX = 300 + 320 * (NewStateIndex % 4);
			Created->NodePosY = 220 * (NewStateIndex / 4);
			++NewStateIndex;
		}

		for (FStateSpec& Spec : StateSpecs)
		{
			const FString SpecContext = Context + TEXT("/") + Spec.Name;
			Spec.Node->Modify();
			if (Spec.bAlias)
			{
				TArray<Props::FKeywordPair> Unmatched;
				Props::Write(ObjectTarget(Spec.Node), StateSkippedProperties(), Spec.Pairs, Unmatched, Diagnostics, SpecContext);
				for (const Props::FKeywordPair& Pair : Unmatched)
				{
					Diagnostics.Add(ErrorCodes::UnknownProperty, EGraphDslErrorKind::Schema,
						FString::Printf(TEXT("an alias has no property named '%s'."), *Pair.Key), SpecContext, Pair.Line);
				}
				if (UAnimStateAliasNode* Alias = Cast<UAnimStateAliasNode>(Spec.Node))
				{
					TSet<TWeakObjectPtr<UAnimStateNodeBase>>& Aliased = Alias->GetAliasedStates();
					Aliased.Reset();
					for (const FString& Target : Spec.AliasOf)
					{
						if (const FStateSpec* TargetSpec = FindSpec(Target))
						{
							Aliased.Add(TargetSpec->Node);
						}
					}
				}
			}
			else if (!Spec.bConduit)
			{
				TArray<Props::FKeywordPair> Unmatched;
				Props::Write(ObjectTarget(Spec.Node), StateSkippedProperties(), Spec.Pairs, Unmatched, Diagnostics, SpecContext);
				for (const Props::FKeywordPair& Pair : Unmatched)
				{
					Diagnostics.Add(ErrorCodes::UnknownProperty, EGraphDslErrorKind::Schema,
						FString::Printf(TEXT("a state has no property named '%s'."), *Pair.Key), SpecContext, Pair.Line);
				}
				if (UAnimStateNode* State = Cast<UAnimStateNode>(Spec.Node))
				{
					Diagnostics.ExpectSuccess(LowerAnimGraph(State->BoundGraph, Spec.Children, Diagnostics), SpecContext);
				}
			}
			else
			{
				if (!Spec.Pairs.IsEmpty())
				{
					Diagnostics.Add(ErrorCodes::UnknownProperty, EGraphDslErrorKind::Schema,
						TEXT("a conduit takes no properties, only :!pos and a (rule expression)."), SpecContext, Spec.Form->Line);
				}
				const FDslForm* RuleForm = nullptr;
				TArray<const FDslForm*> RuleComments;
				for (const FDslForm* Child : Spec.Children)
				{
					if (Child->Head() == Heads::Rule && RuleForm == nullptr)
					{
						RuleForm = Child;
					}
					else if (IsCommentForm(*Child))
					{
						RuleComments.Add(Child);
					}
					else
					{
						Diagnostics.Add(ErrorCodes::MalformedForm, EGraphDslErrorKind::BadArgs,
							FString::Printf(TEXT("a conduit takes one (rule expression) and (comment ...) boxes, found %s."), *DescribeForm(*Child)), SpecContext, Child->Line);
					}
				}
				if (RuleForm == nullptr)
				{
					Diagnostics.Add(ErrorCodes::MissingRule, EGraphDslErrorKind::BadArgs,
						TEXT("a conduit needs a (rule expression)."), SpecContext, Spec.Form->Line);
				}
				else if (UAnimStateConduitNode* Conduit = Cast<UAnimStateConduitNode>(Spec.Node))
				{
					Diagnostics.ExpectSuccess(LowerRule(*Conduit, *RuleForm, Diagnostics, SpecContext), SpecContext);
					Diagnostics.ExpectSuccess(LowerComments(Conduit->BoundGraph, RuleComments, NoMember, NoMemberNames, Diagnostics, SpecContext), SpecContext);
				}
			}
			ApplyNodeMeta(Spec.Node, Spec.Meta);
		}
		if (Diagnostics.HasErrors())
		{
			return false;
		}

		if (Machine->EntryNode != nullptr)
		{
			UEdGraphPin* EntryOutput = Machine->EntryNode->GetOutputPin();
			if (EntryOutput != nullptr)
			{
				EntryOutput->Modify();
				EntryOutput->BreakAllPinLinks();
				if (const FStateSpec* EntrySpec = EntryName.IsEmpty() ? nullptr : FindSpec(EntryName))
				{
					Machine->GetSchema()->TryCreateConnection(EntryOutput, EntrySpec->Node->GetInputPin());
				}
			}
		}

		for (FTransitionSpec& Spec : TransitionSpecs)
		{
			const FString SpecContext = FString::Printf(TEXT("%s/%s->%s"), *Context, *Spec.From, *Spec.To);
			UAnimStateNodeBase* From = FindSpec(Spec.From)->Node;
			UAnimStateNodeBase* To = FindSpec(Spec.To)->Node;
			// Sharing crossfade settings is the editor's to make or end, so the text has to say what the transition does now.
			const TCHAR* SharingMismatch = TEXT("the crossfade sharing of this transition differs from the text. Share or unshare crossfade settings in the editor, then read again.");
			if (Spec.Node == nullptr)
			{
				if (Spec.bSharedCrossfade)
				{
					Diagnostics.Add(ErrorCodes::UnsupportedNode, EGraphDslErrorKind::ApplyFailed, SharingMismatch, SpecContext, Spec.Form->Line);
					continue;
				}
				Spec.Node = CreateMachineNode<UAnimStateTransitionNode>(Machine);
				Spec.Node->CreateConnections(From, To);
				PlaceBetween(Spec.Node, From, To);
			}
			else if (Spec.bSharedCrossfade != Spec.Node->bSharedCrossfade || (Spec.bSharedCrossfade && Spec.SharedCrossfadeName != Spec.Node->SharedCrossfadeName))
			{
				Diagnostics.Add(ErrorCodes::UnsupportedNode, EGraphDslErrorKind::ApplyFailed, SharingMismatch, SpecContext, Spec.Form->Line);
				continue;
			}
			Spec.Node->Modify();
			TArray<Props::FKeywordPair> Unmatched;
			Props::Write(ObjectTarget(Spec.Node), TransitionSkippedProperties(), Spec.Pairs, Unmatched, Diagnostics, SpecContext);
			for (const Props::FKeywordPair& Pair : Unmatched)
			{
				Diagnostics.Add(ErrorCodes::UnknownProperty, EGraphDslErrorKind::Schema,
					FString::Printf(TEXT("a transition has no property named '%s'."), *Pair.Key), SpecContext, Pair.Line);
			}
			// Transitions that share a rule are one graph: sharing is made or ended to match the text, and a shared rule is spelled one way.
			const FString CurrentShare = Spec.Node->bSharedRules ? Spec.Node->SharedRulesName : FString();
			if (Spec.SharedName != CurrentShare)
			{
				if (Spec.SharedName.IsEmpty())
				{
					Spec.Node->UnshareRules();
				}
				else
				{
					UAnimStateTransitionNode* Sharer = nullptr;
					TArray<UAnimStateTransitionNode*> AllTransitions;
					FBlueprintEditorUtils::GetAllNodesOfClass(Blueprint, AllTransitions);
					for (UAnimStateTransitionNode* Candidate : AllTransitions)
					{
						if (Candidate != Spec.Node && Candidate->GetGraph() == Spec.Node->GetGraph() && Candidate->bSharedRules && Candidate->SharedRulesName == Spec.SharedName)
						{
							Sharer = Candidate;
							break;
						}
					}
					if (Sharer != nullptr)
					{
						Spec.Node->UseSharedRules(Sharer);
					}
					else
					{
						// A node that shares its rule graph with transitions the text does not move to this name leaves that graph first.
						bool bLeavesGroup = false;
						if (Spec.Node->bSharedRules)
						{
							for (UAnimStateTransitionNode* Candidate : AllTransitions)
							{
								if (Candidate != Spec.Node && Candidate->BoundGraph == Spec.Node->BoundGraph)
								{
									bLeavesGroup |= !TransitionSpecs.ContainsByPredicate([Candidate, &Spec](const FTransitionSpec& Other)
									{
										return Other.Node == Candidate && Other.SharedName == Spec.SharedName;
									});
								}
							}
						}
						if (bLeavesGroup)
						{
							Spec.Node->UnshareRules();
						}
						Spec.Node->MakeRulesShareable(Spec.SharedName);
					}
				}
			}
			if (!Spec.SharedName.IsEmpty())
			{
				TArray<FDslForm> Spelled{ *Spec.Rule };
				for (const FDslForm* Box : Spec.Comments)
				{
					Spelled.Add(*Box);
				}
				const FString Spelling = FDslFormatter::Format(Spelled);
				// A share name is only unique within its state machine.
				const FString Key = Spec.Node->GetGraph()->GetPathName() + TEXT("|") + Spec.SharedName.ToLower();
				if (const TPair<FString, FString>* Known = Diagnostics.SharedRuleSpellings.Find(Key))
				{
					if (Known->Key != Spelling)
					{
						Diagnostics.Add(ErrorCodes::MalformedForm, EGraphDslErrorKind::BadArgs,
							FString::Printf(TEXT("the rule shared as '%s' is spelled two ways: here, and at %s. Transitions that share a rule are one graph, so spell it the same way everywhere."), *Spec.SharedName, *Known->Value),
							SpecContext, Spec.Form->Line);
						continue;
					}
				}
				else
				{
					Diagnostics.SharedRuleSpellings.Add(Key, TPair<FString, FString>(Spelling, SpecContext));
				}
			}
			Diagnostics.ExpectSuccess(LowerRule(*Spec.Node, *Spec.Rule, Diagnostics, SpecContext), SpecContext);
			Diagnostics.ExpectSuccess(LowerComments(Spec.Node->BoundGraph, Spec.Comments, NoMember, NoMemberNames, Diagnostics, SpecContext), SpecContext);
			ApplyNodeMeta(Spec.Node, Spec.Meta);
		}
		return LowerComments(Machine, CommentForms,
			[&FindSpec](const FString& Name) -> UEdGraphNode*
			{
				const FStateSpec* Spec = FindSpec(Name);
				return Spec != nullptr ? Spec->Node : nullptr;
			},
			[](const UEdGraphNode* Node) { return IsStateLike(Node) ? CastChecked<UAnimStateNodeBase>(Node)->GetStateName() : FString(); }, Diagnostics, Context);
	}
}
