// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/Nodes/MovieGraphOperatorNode.h"

#include "MovieGraphStringNodes.generated.h"

#define UE_API MOVIERENDERPIPELINECORE_API

/** Base class for nodes that test a String input (String) against a second String input and output a Bool. */
UCLASS(MinimalAPI, Abstract)
class UMovieGraphStringOperatorNode : public UMovieGraphOperatorNode
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	UE_API virtual FText GetMenuCategory() const override;
#endif

	/** Whether the test is case sensitive. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "String")
	bool bCaseSensitive = false;

protected:
	//~ Begin UMovieGraphOperatorNode interface
	UE_API virtual bool Evaluate(TConstArrayView<FString> InOperandValues, FString& OutResult) const override;
	UE_API virtual EMovieGraphValueType GetOperandValueType(const int32 InIndex) const override;
	UE_API virtual FName GetOperandPinNameForIndex(const int32 InIndex) const override;
	//~ End UMovieGraphOperatorNode interface

	/** Gets the name of the second input's pin (the first one is "String"). */
	virtual FName GetSecondOperandPinName() const PURE_VIRTUAL(UMovieGraphStringOperatorNode::GetSecondOperandPinName, return NAME_None;);

	/** Computes the result for the given String (InString) and second input (InOther). */
	virtual bool EvaluateStrings(const FString& InString, const FString& InOther, const ESearchCase::Type InSearchCase) const PURE_VIRTUAL(UMovieGraphStringOperatorNode::EvaluateStrings, return false;);
};

/** Outputs true if String contains Substring. An empty Substring is contained in every String. */
UCLASS(MinimalAPI)
class UMovieGraphStringContainsNode : public UMovieGraphStringOperatorNode
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphStringContainsNode();

#if WITH_EDITOR
	UE_API virtual FText GetKeywords() const override;
#endif

protected:
	UE_API virtual FName GetSecondOperandPinName() const override;
	UE_API virtual bool EvaluateStrings(const FString& InString, const FString& InOther, const ESearchCase::Type InSearchCase) const override;
#if WITH_EDITOR
	UE_API virtual FText GetOperatorName() const override;
	UE_API virtual FText GetOperatorSymbol() const override;
#endif
};

/** Outputs true if String starts with Prefix. Every String starts with an empty Prefix. */
UCLASS(MinimalAPI)
class UMovieGraphStringStartsWithNode : public UMovieGraphStringOperatorNode
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphStringStartsWithNode();

#if WITH_EDITOR
	UE_API virtual FText GetKeywords() const override;
#endif

protected:
	UE_API virtual FName GetSecondOperandPinName() const override;
	UE_API virtual bool EvaluateStrings(const FString& InString, const FString& InOther, const ESearchCase::Type InSearchCase) const override;
#if WITH_EDITOR
	UE_API virtual FText GetOperatorName() const override;
	UE_API virtual FText GetOperatorSymbol() const override;
#endif
};

/** Outputs true if String ends with Suffix. Every String ends with an empty Suffix. */
UCLASS(MinimalAPI)
class UMovieGraphStringEndsWithNode : public UMovieGraphStringOperatorNode
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphStringEndsWithNode();

#if WITH_EDITOR
	UE_API virtual FText GetKeywords() const override;
#endif

protected:
	UE_API virtual FName GetSecondOperandPinName() const override;
	UE_API virtual bool EvaluateStrings(const FString& InString, const FString& InOther, const ESearchCase::Type InSearchCase) const override;
#if WITH_EDITOR
	UE_API virtual FText GetOperatorName() const override;
	UE_API virtual FText GetOperatorSymbol() const override;
#endif
};

/**
 * Outputs true if String matches Pattern, where * in the pattern matches any sequence of characters (including none) and ? matches at most one
 * character (FString::MatchesWildcard() semantics). For example, "sh0*_fx" matches "sh010_fx" and "sh0200_fx".
 */
UCLASS(MinimalAPI)
class UMovieGraphStringMatchesWildcardNode : public UMovieGraphStringOperatorNode
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphStringMatchesWildcardNode();

#if WITH_EDITOR
	UE_API virtual FText GetKeywords() const override;
#endif

protected:
	UE_API virtual FName GetSecondOperandPinName() const override;
	UE_API virtual bool EvaluateStrings(const FString& InString, const FString& InOther, const ESearchCase::Type InSearchCase) const override;
#if WITH_EDITOR
	UE_API virtual FText GetOperatorName() const override;
	UE_API virtual FText GetOperatorSymbol() const override;
#endif
};

#undef UE_API
