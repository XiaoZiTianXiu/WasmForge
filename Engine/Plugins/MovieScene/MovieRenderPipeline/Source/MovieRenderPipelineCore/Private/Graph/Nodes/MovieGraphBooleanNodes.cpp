// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/Nodes/MovieGraphBooleanNodes.h"

#include "Algo/AllOf.h"
#include "Algo/AnyOf.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphBooleanNodes)

#define LOCTEXT_NAMESPACE "MovieGraphNodes"

namespace UE::MovieGraph::BooleanNodes::Private
{
	/** AND and OR take up to one input per letter (A to Z). */
	constexpr int32 MaxNumVariadicOperands = 26;
}

#if WITH_EDITOR
FText UMovieGraphBooleanOperatorNode::GetMenuCategory() const
{
	static const FText Category = LOCTEXT("NodeCategory_BooleanOperators", "Operators|Boolean");
	return Category;
}
#endif

bool UMovieGraphBooleanOperatorNode::Evaluate(TConstArrayView<FString> InOperandValues, FString& OutResult) const
{
	TArray<bool, TInlineAllocator<4>> Values;
	Values.SetNumUninitialized(InOperandValues.Num());

	for (int32 Index = 0; Index < InOperandValues.Num(); ++Index)
	{
		if (!ParseBool(InOperandValues[Index], Values[Index]))
		{
			return false;
		}
	}

	OutResult = LexToString(EvaluateBooleans(Values));
	return true;
}

UMovieGraphAndNode::UMovieGraphAndNode()
{
	CreateDefaultOperands(GetMinNumOperands(), EMovieGraphValueType::Bool);
}

int32 UMovieGraphAndNode::GetMaxNumOperands() const
{
	return UE::MovieGraph::BooleanNodes::Private::MaxNumVariadicOperands;
}

bool UMovieGraphAndNode::EvaluateBooleans(TConstArrayView<bool> InOperands) const
{
	return Algo::AllOf(InOperands);
}

#if WITH_EDITOR
FText UMovieGraphAndNode::GetKeywords() const
{
	static const FText Keywords = LOCTEXT("AndNode_Keywords", "and && & all both boolean logic operator conditional");
	return Keywords;
}

FText UMovieGraphAndNode::GetOperatorName() const
{
	static const FText Name = LOCTEXT("NodeName_And", "AND");
	return Name;
}

FText UMovieGraphAndNode::GetOperatorSymbol() const
{
	static const FText Symbol = LOCTEXT("NodeSymbol_And", "AND");
	return Symbol;
}
#endif

UMovieGraphOrNode::UMovieGraphOrNode()
{
	CreateDefaultOperands(GetMinNumOperands(), EMovieGraphValueType::Bool);
}

int32 UMovieGraphOrNode::GetMaxNumOperands() const
{
	return UE::MovieGraph::BooleanNodes::Private::MaxNumVariadicOperands;
}

bool UMovieGraphOrNode::EvaluateBooleans(TConstArrayView<bool> InOperands) const
{
	return Algo::AnyOf(InOperands);
}

#if WITH_EDITOR
FText UMovieGraphOrNode::GetKeywords() const
{
	static const FText Keywords = LOCTEXT("OrNode_Keywords", "or || | any either boolean logic operator conditional");
	return Keywords;
}

FText UMovieGraphOrNode::GetOperatorName() const
{
	static const FText Name = LOCTEXT("NodeName_Or", "OR");
	return Name;
}

FText UMovieGraphOrNode::GetOperatorSymbol() const
{
	static const FText Symbol = LOCTEXT("NodeSymbol_Or", "OR");
	return Symbol;
}
#endif

UMovieGraphNotNode::UMovieGraphNotNode()
{
	CreateDefaultOperands(GetMinNumOperands(), EMovieGraphValueType::Bool);
}

int32 UMovieGraphNotNode::GetMinNumOperands() const
{
	return 1;
}

bool UMovieGraphNotNode::EvaluateBooleans(TConstArrayView<bool> InOperands) const
{
	return !InOperands[0];
}

#if WITH_EDITOR
FText UMovieGraphNotNode::GetKeywords() const
{
	static const FText Keywords = LOCTEXT("NotNode_Keywords", "not ! invert negate opposite boolean logic operator conditional");
	return Keywords;
}

FText UMovieGraphNotNode::GetOperatorName() const
{
	static const FText Name = LOCTEXT("NodeName_Not", "NOT");
	return Name;
}

FText UMovieGraphNotNode::GetOperatorSymbol() const
{
	static const FText Symbol = LOCTEXT("NodeSymbol_Not", "NOT");
	return Symbol;
}
#endif

UMovieGraphXorNode::UMovieGraphXorNode()
{
	CreateDefaultOperands(GetMinNumOperands(), EMovieGraphValueType::Bool);
}

bool UMovieGraphXorNode::EvaluateBooleans(TConstArrayView<bool> InOperands) const
{
	return InOperands[0] != InOperands[1];
}

#if WITH_EDITOR
FText UMovieGraphXorNode::GetKeywords() const
{
	static const FText Keywords = LOCTEXT("XorNode_Keywords", "xor ^ exclusive or boolean logic operator conditional");
	return Keywords;
}

FText UMovieGraphXorNode::GetOperatorName() const
{
	static const FText Name = LOCTEXT("NodeName_Xor", "XOR");
	return Name;
}

FText UMovieGraphXorNode::GetOperatorSymbol() const
{
	static const FText Symbol = LOCTEXT("NodeSymbol_Xor", "XOR");
	return Symbol;
}
#endif

#undef LOCTEXT_NAMESPACE
