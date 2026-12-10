// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/Nodes/MovieGraphOperatorNode.h"

#include "MovieGraphBooleanNodes.generated.h"

#define UE_API MOVIERENDERPIPELINECORE_API

/** Base class for nodes that combine Bool inputs into a Bool result. */
UCLASS(MinimalAPI, Abstract)
class UMovieGraphBooleanOperatorNode : public UMovieGraphOperatorNode
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	UE_API virtual FText GetMenuCategory() const override;
#endif

protected:
	UE_API virtual bool Evaluate(TConstArrayView<FString> InOperandValues, FString& OutResult) const override;

	/** Computes the result from the parsed operand values. */
	virtual bool EvaluateBooleans(TConstArrayView<bool> InOperands) const PURE_VIRTUAL(UMovieGraphBooleanOperatorNode::EvaluateBooleans, return false;);
};

/** Outputs true if all of its inputs are true. Inputs can be added and removed (2 to 26 inputs). */
UCLASS(MinimalAPI)
class UMovieGraphAndNode : public UMovieGraphBooleanOperatorNode
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphAndNode();

	UE_API virtual int32 GetMaxNumOperands() const override;
#if WITH_EDITOR
	UE_API virtual FText GetKeywords() const override;
#endif

protected:
	UE_API virtual bool EvaluateBooleans(TConstArrayView<bool> InOperands) const override;
#if WITH_EDITOR
	UE_API virtual FText GetOperatorName() const override;
	UE_API virtual FText GetOperatorSymbol() const override;
#endif
};

/** Outputs true if any of its inputs is true. Inputs can be added and removed (2 to 26 inputs). */
UCLASS(MinimalAPI)
class UMovieGraphOrNode : public UMovieGraphBooleanOperatorNode
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphOrNode();

	UE_API virtual int32 GetMaxNumOperands() const override;
#if WITH_EDITOR
	UE_API virtual FText GetKeywords() const override;
#endif

protected:
	UE_API virtual bool EvaluateBooleans(TConstArrayView<bool> InOperands) const override;
#if WITH_EDITOR
	UE_API virtual FText GetOperatorName() const override;
	UE_API virtual FText GetOperatorSymbol() const override;
#endif
};

/** Outputs the opposite of its input. */
UCLASS(MinimalAPI)
class UMovieGraphNotNode : public UMovieGraphBooleanOperatorNode
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphNotNode();

	UE_API virtual int32 GetMinNumOperands() const override;
#if WITH_EDITOR
	UE_API virtual FText GetKeywords() const override;
#endif

protected:
	UE_API virtual bool EvaluateBooleans(TConstArrayView<bool> InOperands) const override;
#if WITH_EDITOR
	UE_API virtual FText GetOperatorName() const override;
	UE_API virtual FText GetOperatorSymbol() const override;
#endif
};

/** Outputs true if exactly one of its two inputs is true. */
UCLASS(MinimalAPI)
class UMovieGraphXorNode : public UMovieGraphBooleanOperatorNode
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphXorNode();

#if WITH_EDITOR
	UE_API virtual FText GetKeywords() const override;
#endif

protected:
	UE_API virtual bool EvaluateBooleans(TConstArrayView<bool> InOperands) const override;
#if WITH_EDITOR
	UE_API virtual FText GetOperatorName() const override;
	UE_API virtual FText GetOperatorSymbol() const override;
#endif
};

#undef UE_API
