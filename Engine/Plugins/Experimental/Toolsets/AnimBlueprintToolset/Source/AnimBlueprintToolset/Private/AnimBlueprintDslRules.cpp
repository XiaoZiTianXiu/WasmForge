// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimBlueprintDslRules.h"

#include "AnimGraphEditorUtils.h"
#include "AnimBlueprintDslErrorCodes.h"
#include "AnimBlueprintDslShared.h"
#include "AnimGraphNode_TransitionResult.h"
#include "AnimStateConduitNode.h"
#include "AnimStateTransitionNode.h"
#include "BlueprintDslGraphExpression.h"
#include "EdGraph/EdGraph.h"
#include "GraphDsl/DslFormatter.h"

namespace UE::GraphDsl::AnimBlueprintDsl
{
	namespace
	{
		constexpr const TCHAR* CanEnterTransitionPinName = TEXT("bCanEnterTransition");

		UEdGraph* RuleGraphOf(UAnimStateTransitionNode& Transition)
		{
			// A shared rule is the graph of every transition that shares it, and a custom blend or an automatic rule leaves this graph as it is.
			return Transition.BoundGraph;
		}

		UEdGraph* RuleGraphOf(UAnimStateConduitNode& Conduit)
		{
			return Conduit.BoundGraph;
		}

		// What the dialect can say about a rule: the expression, or why there is none.
		struct FRuleReading
		{
			UAnimGraphNode_TransitionResult* ResultNode = nullptr;
			BlueprintDsl::FBlueprintDslExpressionBody Expression;

			// Set when the rule is the pin's binding to a property or function of the Animation Blueprint, not nodes.
			bool bBound = false;

			// Set when the rule cannot be spelled. The kind is bound or unspellable.
			FString OpaqueKind;
			FString OpaqueReason;

			bool IsReadable() const { return OpaqueKind.IsEmpty(); }
		};

		FRuleReading ReadRule(UEdGraph* RuleGraph)
		{
			FRuleReading Reading;
			const auto Opaque = [&Reading](const TCHAR* Kind, const FString& Reason)
			{
				Reading.OpaqueKind = Kind;
				Reading.OpaqueReason = Reason;
			};
			if (RuleGraph != nullptr)
			{
				for (UEdGraphNode* Node : RuleGraph->Nodes)
				{
					if (UAnimGraphNode_TransitionResult* Result = Cast<UAnimGraphNode_TransitionResult>(Node))
					{
						Reading.ResultNode = Result;
						break;
					}
				}
			}
			if (RuleGraph == nullptr || Reading.ResultNode == nullptr)
			{
				Opaque(TEXT("unspellable"), TEXT("the rule graph has no transition result node"));
				return Reading;
			}
			if (Reading.ResultNode->HasBinding(CanEnterTransitionPinName))
			{
				// The pin reads a bound property or function, not the nodes behind it. It is spelled as the property access it is.
				if (!TryMakeBoundForm(*Reading.ResultNode, CanEnterTransitionPinName, Reading.Expression.Final))
				{
					Opaque(TEXT("bound"), TEXT("the rule is bound to a property or function"));
					return Reading;
				}
				Reading.bBound = true;
				return Reading;
			}
			FGraphDslError Error;
			if (!BlueprintDsl::RaiseExpressionInput(*RuleGraph, *Reading.ResultNode, CanEnterTransitionPinName, Reading.Expression, Error))
			{
				Opaque(TEXT("unspellable"), OneLineOf(Error));
				return Reading;
			}
			return Reading;
		}

		bool IsOpaqueMarker(const FDslForm& RuleForm)
		{
			return RuleForm.Kind == EDslFormKind::List && RuleForm.Items.Num() == 2
				&& RuleForm.Items[1].Kind == EDslFormKind::List && RuleForm.Items[1].Head() == Heads::Opaque;
		}

		FString SpellingOf(const BlueprintDsl::FBlueprintDslExpressionBody& Expression)
		{
			TArray<FDslForm> Forms = Expression.Binds;
			Forms.Add(Expression.Final);
			return FDslFormatter::Format(Forms);
		}

		void RaiseRuleOf(UEdGraph* RuleGraph, FDslForm& OutRule)
		{
			const FRuleReading Reading = ReadRule(RuleGraph);
			TArray<FDslForm> Items;
			Items.Add(FDslForm::MakeSymbol(Heads::Rule));
			if (Reading.IsReadable())
			{
				Items.Append(Reading.Expression.Binds);
				Items.Add(Reading.Expression.Final);
			}
			else
			{
				// A rule the dialect cannot spell reads as a marker, so the rest of the scope still reads.
				Items.Add(MakeOpaque(Reading.OpaqueKind, Reading.OpaqueReason));
			}
			OutRule = FDslForm::MakeList(MoveTemp(Items));
		}

		bool LowerRuleOf(UEdGraph* RuleGraph, const FDslForm& RuleForm, FDiagnostics& Diagnostics, const FString& Context)
		{
			if (RuleForm.Kind != EDslFormKind::List || RuleForm.Items.Num() < 2)
			{
				Diagnostics.Add(ErrorCodes::MissingRule, EGraphDslErrorKind::BadArgs,
					TEXT("a rule is (rule bind... expression), for example (rule (> (`self.Speed`) 5.0))."), Context, RuleForm.Line);
				return false;
			}
			const FRuleReading Reading = ReadRule(RuleGraph);

			if (IsOpaqueMarker(RuleForm))
			{
				// A marker stands for a rule left as it is. It has to be the one Read gives now, or the text is out of date.
				const FDslForm& Marker = RuleForm.Items[1];
				if (Reading.IsReadable())
				{
					Diagnostics.Add(ErrorCodes::MalformedForm, EGraphDslErrorKind::BadArgs,
						TEXT("this rule can be read now, so (opaque ...) does not apply. Read it again and write the expression."), Context, RuleForm.Line);
					return false;
				}
				const bool bSame = Marker.Items.Num() == 3 && Marker.Items[1].StringValue == Reading.OpaqueKind && Marker.Items[2].StringValue == Reading.OpaqueReason;
				if (!bSame)
				{
					Diagnostics.Add(ErrorCodes::StaleRule, EGraphDslErrorKind::BadArgs,
						FString::Printf(TEXT("the rule is no longer the one that was read (it is now %s: %s). Read it again."), *Reading.OpaqueKind, *Reading.OpaqueReason),
						Context, RuleForm.Line);
					return false;
				}
				return true;
			}

			// A rule the dialect cannot read is never overwritten, since the write would delete its nodes without a trace in the text.
			if (!Reading.IsReadable())
			{
				Diagnostics.Add(ErrorCodes::UnsupportedRule, EGraphDslErrorKind::ApplyFailed,
					FString::Printf(TEXT("the current rule is %s (%s), so it is not overwritten. Change it in the editor first."), *Reading.OpaqueKind, *Reading.OpaqueReason),
					Context, RuleForm.Line);
				return false;
			}

			// The pin takes false for a literal that is not a boolean, so the transition would never fire and the text would not say why.
			const FDslForm& Final = RuleForm.Items.Last();
			if (Final.Kind == EDslFormKind::Int || Final.Kind == EDslFormKind::Float || Final.Kind == EDslFormKind::String)
			{
				Diagnostics.Add(ErrorCodes::MalformedForm, EGraphDslErrorKind::BadArgs,
					TEXT("a rule is one boolean expression, such as true or (> (`self.Speed`) 5.0). A number or a string is not one."), Context, Final.Line);
				return false;
			}

			BlueprintDsl::FBlueprintDslExpressionBody Expression;
			for (int32 Index = 1; Index < RuleForm.Items.Num() - 1; ++Index)
			{
				Expression.Binds.Add(RuleForm.Items[Index]);
			}
			Expression.Final = RuleForm.Items.Last();

			// A rule the text leaves as it is keeps its nodes, with their positions and comments.
			if (SpellingOf(Expression) == SpellingOf(Reading.Expression))
			{
				return true;
			}

			TArray<FString> BoundPath;
			FName BoundContext;
			if (RuleForm.Items.Num() == 2 && TryReadBoundForm(RuleForm.Items[1], BoundPath, BoundContext))
			{
				// A bare property access is the pin's own binding: nothing is wired, and the nodes that fed it no longer do.
				FString BindError;
				// What was wired to the pin goes first, so the binding does not leave its nodes behind unwired.
				if (!ClearExpressionInput(*RuleGraph, *Reading.ResultNode, CanEnterTransitionPinName, Diagnostics, Context))
				{
					return false;
				}
				if (!FAnimGraphEditorUtils::SetPropertyBinding(*Reading.ResultNode, CanEnterTransitionPinName, BoundPath, BoundContext, BindError))
				{
					Diagnostics.Add(ErrorCodes::MalformedForm, EGraphDslErrorKind::BadArgs, BindError, Context, RuleForm.Line);
					return false;
				}
				return true;
			}
			if (Reading.bBound)
			{
				// Any other rule is nodes, so the pin gives up its binding first.
				// RemoveBindings does not record the binding for undo, so the clear goes through the call that does.
				FAnimGraphEditorUtils::ClearPropertyBinding(*Reading.ResultNode, CanEnterTransitionPinName);
			}

			TArray<FString> Warnings;
			FGraphDslError Error;
			if (!BlueprintDsl::LowerExpressionInput(*RuleGraph, *Reading.ResultNode, CanEnterTransitionPinName, Expression, Warnings, Error))
			{
				Diagnostics.AddError(Error, Context);
				return false;
			}
			Diagnostics.Warnings.Append(MoveTemp(Warnings));
			return true;
		}
	}

	void RaiseRule(UAnimStateTransitionNode& Transition, FDslForm& OutRule)
	{
		RaiseRuleOf(RuleGraphOf(Transition), OutRule);
	}

	void RaiseRule(UAnimStateConduitNode& Conduit, FDslForm& OutRule)
	{
		RaiseRuleOf(RuleGraphOf(Conduit), OutRule);
	}

	bool LowerRule(UAnimStateTransitionNode& Transition, const FDslForm& RuleForm, FDiagnostics& Diagnostics, const FString& Context)
	{
		return LowerRuleOf(RuleGraphOf(Transition), RuleForm, Diagnostics, Context);
	}

	bool LowerRule(UAnimStateConduitNode& Conduit, const FDslForm& RuleForm, FDiagnostics& Diagnostics, const FString& Context)
	{
		return LowerRuleOf(RuleGraphOf(Conduit), RuleForm, Diagnostics, Context);
	}
}
