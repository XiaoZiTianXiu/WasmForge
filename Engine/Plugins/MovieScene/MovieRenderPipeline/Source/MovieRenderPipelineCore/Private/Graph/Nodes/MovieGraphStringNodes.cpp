// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Graph/Nodes/MovieGraphStringNodes.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MovieGraphStringNodes)

#define LOCTEXT_NAMESPACE "MovieGraphNodes"

namespace UE::MovieGraph::StringNodes::Private
{
	static const FName StringPinName("String");
	static const FName SubstringPinName("Substring");
	static const FName PrefixPinName("Prefix");
	static const FName SuffixPinName("Suffix");
	static const FName PatternPinName("Pattern");
}

#if WITH_EDITOR
FText UMovieGraphStringOperatorNode::GetMenuCategory() const
{
	static const FText Category = LOCTEXT("NodeCategory_StringOperators", "Operators|String");
	return Category;
}
#endif

bool UMovieGraphStringOperatorNode::Evaluate(TConstArrayView<FString> InOperandValues, FString& OutResult) const
{
	if (InOperandValues.Num() != 2)
	{
		return false;
	}

	OutResult = LexToString(EvaluateStrings(InOperandValues[0], InOperandValues[1], bCaseSensitive ? ESearchCase::CaseSensitive : ESearchCase::IgnoreCase));
	return true;
}

EMovieGraphValueType UMovieGraphStringOperatorNode::GetOperandValueType(const int32 InIndex) const
{
	return EMovieGraphValueType::String;
}

FName UMovieGraphStringOperatorNode::GetOperandPinNameForIndex(const int32 InIndex) const
{
	return (InIndex == 0) ? UE::MovieGraph::StringNodes::Private::StringPinName : GetSecondOperandPinName();
}

UMovieGraphStringContainsNode::UMovieGraphStringContainsNode()
{
	CreateDefaultOperands(GetMinNumOperands(), EMovieGraphValueType::String);
}

FName UMovieGraphStringContainsNode::GetSecondOperandPinName() const
{
	return UE::MovieGraph::StringNodes::Private::SubstringPinName;
}

bool UMovieGraphStringContainsNode::EvaluateStrings(const FString& InString, const FString& InOther, const ESearchCase::Type InSearchCase) const
{
	return InString.Contains(InOther, InSearchCase);
}

#if WITH_EDITOR
FText UMovieGraphStringContainsNode::GetKeywords() const
{
	static const FText Keywords = LOCTEXT("StringContainsNode_Keywords", "contains substring find search includes string text name operator conditional");
	return Keywords;
}

FText UMovieGraphStringContainsNode::GetOperatorName() const
{
	static const FText Name = LOCTEXT("NodeName_StringContains", "Contains (String)");
	return Name;
}

FText UMovieGraphStringContainsNode::GetOperatorSymbol() const
{
	static const FText Symbol = LOCTEXT("NodeSymbol_StringContains", "contains");
	return Symbol;
}
#endif

UMovieGraphStringStartsWithNode::UMovieGraphStringStartsWithNode()
{
	CreateDefaultOperands(GetMinNumOperands(), EMovieGraphValueType::String);
}

FName UMovieGraphStringStartsWithNode::GetSecondOperandPinName() const
{
	return UE::MovieGraph::StringNodes::Private::PrefixPinName;
}

bool UMovieGraphStringStartsWithNode::EvaluateStrings(const FString& InString, const FString& InOther, const ESearchCase::Type InSearchCase) const
{
	// FString::StartsWith() is false for an empty prefix, which would disagree with Contains (true for an empty substring)
	return InOther.IsEmpty() || InString.StartsWith(InOther, InSearchCase);
}

#if WITH_EDITOR
FText UMovieGraphStringStartsWithNode::GetKeywords() const
{
	static const FText Keywords = LOCTEXT("StringStartsWithNode_Keywords", "starts with begins prefix string text name operator conditional");
	return Keywords;
}

FText UMovieGraphStringStartsWithNode::GetOperatorName() const
{
	static const FText Name = LOCTEXT("NodeName_StringStartsWith", "Starts With (String)");
	return Name;
}

FText UMovieGraphStringStartsWithNode::GetOperatorSymbol() const
{
	static const FText Symbol = LOCTEXT("NodeSymbol_StringStartsWith", "starts with");
	return Symbol;
}
#endif

UMovieGraphStringEndsWithNode::UMovieGraphStringEndsWithNode()
{
	CreateDefaultOperands(GetMinNumOperands(), EMovieGraphValueType::String);
}

FName UMovieGraphStringEndsWithNode::GetSecondOperandPinName() const
{
	return UE::MovieGraph::StringNodes::Private::SuffixPinName;
}

bool UMovieGraphStringEndsWithNode::EvaluateStrings(const FString& InString, const FString& InOther, const ESearchCase::Type InSearchCase) const
{
	// FString::EndsWith() is false for an empty suffix, which would disagree with Contains (true for an empty substring)
	return InOther.IsEmpty() || InString.EndsWith(InOther, InSearchCase);
}

#if WITH_EDITOR
FText UMovieGraphStringEndsWithNode::GetKeywords() const
{
	static const FText Keywords = LOCTEXT("StringEndsWithNode_Keywords", "ends with suffix string text name operator conditional");
	return Keywords;
}

FText UMovieGraphStringEndsWithNode::GetOperatorName() const
{
	static const FText Name = LOCTEXT("NodeName_StringEndsWith", "Ends With (String)");
	return Name;
}

FText UMovieGraphStringEndsWithNode::GetOperatorSymbol() const
{
	static const FText Symbol = LOCTEXT("NodeSymbol_StringEndsWith", "ends with");
	return Symbol;
}
#endif

UMovieGraphStringMatchesWildcardNode::UMovieGraphStringMatchesWildcardNode()
{
	CreateDefaultOperands(GetMinNumOperands(), EMovieGraphValueType::String);
}

FName UMovieGraphStringMatchesWildcardNode::GetSecondOperandPinName() const
{
	return UE::MovieGraph::StringNodes::Private::PatternPinName;
}

bool UMovieGraphStringMatchesWildcardNode::EvaluateStrings(const FString& InString, const FString& InOther, const ESearchCase::Type InSearchCase) const
{
	return InString.MatchesWildcard(InOther, InSearchCase);
}

#if WITH_EDITOR
FText UMovieGraphStringMatchesWildcardNode::GetKeywords() const
{
	static const FText Keywords = LOCTEXT("StringMatchesWildcardNode_Keywords", "matches wildcard pattern glob * ? like shot camera name string text operator conditional");
	return Keywords;
}

FText UMovieGraphStringMatchesWildcardNode::GetOperatorName() const
{
	static const FText Name = LOCTEXT("NodeName_StringMatchesWildcard", "Matches Wildcard (String)");
	return Name;
}

FText UMovieGraphStringMatchesWildcardNode::GetOperatorSymbol() const
{
	static const FText Symbol = LOCTEXT("NodeSymbol_StringMatchesWildcard", "matches");
	return Symbol;
}
#endif

#undef LOCTEXT_NAMESPACE
