// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ArrayView.h"
#include "Graph/MovieGraphNode.h"

#include "MovieGraphOperatorNode.generated.h"

#define UE_API MOVIERENDERPIPELINECORE_API

class UEnum;
class UMovieGraphValueContainer;

/**
 * Base class for nodes that compute a value from their inputs (operands), such as the boolean, comparison, and string nodes. The computed value
 * is provided by the Result output pin, which can drive anything that takes a value of the same type: the Condition pin of a Branch node, the
 * Selected Option pin of a Select node, an exposed node property, or another operator node.
 *
 * Each operand has an input pin. If the pin is connected, the connected value is used; otherwise, the operand's value set on the node (in the
 * Details panel, or with SetOperandValue()) is used. If a connected operand can't be resolved, or the operands can't be evaluated, the result is
 * unresolved; a Branch node then follows neither branch, the same as for an unconnected Condition pin.
 */
UCLASS(MinimalAPI, Abstract)
class UMovieGraphOperatorNode : public UMovieGraphNode
{
	GENERATED_BODY()

public:
	/** The name of the output pin that provides the node's result. */
	static UE_API const FName ResultPinName;

	UMovieGraphOperatorNode() = default;

	//~ Begin UMovieGraphNode interface
	UE_API virtual TArray<FMovieGraphPinProperties> GetInputPinProperties() const override;
	UE_API virtual TArray<FMovieGraphPinProperties> GetOutputPinProperties() const override;
	UE_API virtual bool ResolveValueForOutputPin(const FName& InPinName, const FMovieGraphEvaluationContext& InContext, FString& OutResolvedValue) const override final;
	UE_API virtual bool CanBeDisabled() const override;
	UE_API virtual bool GetCustomPromotionDefaultValue(const FMovieGraphPropertyInfo& InPropertyInfo, FString& OutSerializedValue) const override;
#if WITH_EDITOR
	UE_API virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;
	UE_API virtual FLinearColor GetNodeTitleColor() const override;
	UE_API virtual FSlateIcon GetIconAndTint(FLinearColor& OutColor) const override;
#endif
	//~ End UMovieGraphNode interface

	//~ Begin UObject interface
	UE_API virtual void PostLoad() override;
#if WITH_EDITOR
	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
	//~ End UObject interface

	/** Gets the number of operands (inputs) that the node has. */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API int32 GetNumOperands() const;

	/** Gets the smallest number of operands the node can have. */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API virtual int32 GetMinNumOperands() const;

	/** Gets the largest number of operands the node can have. Nodes whose minimum and maximum differ take a variable number of inputs. */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API virtual int32 GetMaxNumOperands() const;

	/** Determines if inputs can be added to and removed from the node (see SetNumOperands(), AddOperand(), and RemoveOperand()). */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API bool HasVariableNumOperands() const;

	/**
	 * Sets the number of operands, adding inputs at the end (with the default value) or removing the last inputs (along with their connections).
	 * Only nodes that take a variable number of inputs support this.
	 *
	 * Raises a script error, and changes nothing, if the count is outside [GetMinNumOperands(), GetMaxNumOperands()].
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API void SetNumOperands(const int32 InNumOperands);

	/** Adds an operand (with the default value) after the last one. Raises a script error, and changes nothing, if the node already has GetMaxNumOperands() operands. */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API void AddOperand();

	/**
	 * Removes the operand at InIndex along with its pin's connection. The operands after it move up one place, keeping their values and connections,
	 * and their pins are renamed to match their new places (eg, removing B renames C to B).
	 *
	 * Raises a script error, and changes nothing, if the index is invalid or the node only has GetMinNumOperands() operands.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API void RemoveOperand(const int32 InIndex);

	/** Gets the name of the input pin for the operand at InIndex, or None if the index is invalid. */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API FName GetOperandPinName(const int32 InIndex) const;

	/** Gets the index of the operand that has the input pin named InPinName, or INDEX_NONE (-1) if there isn't one. */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API int32 GetOperandIndexForPinName(const FName& InPinName) const;

	/**
	 * Sets the value of the operand at InIndex. This value is used when the operand's pin isn't connected. The value is given in the same format
	 * that GetOperandValue() returns: "true" or "false" for Bool, a whole number for Byte, Int32, and Int64, a number (eg, "1.5") for Float and
	 * Double, the text itself for Name, String, and Text, and the enumerator's name or display name for Enum.
	 *
	 * Raises a script error, and changes nothing, if the index is invalid or the value isn't valid for the operand's type.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API void SetOperandValue(const int32 InIndex, const FString& InValue);

	/** Gets the value of the operand at InIndex that is set on the node (see SetOperandValue()). Raises a script error, and returns an empty string, if the index is invalid. */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API FString GetOperandValue(const int32 InIndex) const;

	/** Gets the containers that hold the operand values set on the node. */
	UE_API const TArray<TObjectPtr<UMovieGraphValueContainer>>& GetOperandContainers() const;

	/** Gets the name of the property that holds the operand values. */
	static UE_API FName GetOperandsPropertyName();

	/**
	 * Parses a Bool value given as "true" or "false" (in any case) or as a decimal whole number (non-zero is true), ignoring surrounding
	 * whitespace. Returns false if the value isn't a valid Bool.
	 */
	static UE_API bool ParseBool(const FString& InValue, bool& bOutValue);

	/** Parses an optionally-signed whole number that fits in an int64. Returns false if the value isn't a valid whole number. */
	static UE_API bool ParseInteger(const FString& InValue, int64& OutValue);

	/** Parses a finite decimal number with an optional sign and exponent (eg, "-1.5", "2", "1e-3"). Returns false for invalid or overflowing values. */
	static UE_API bool ParseFloatingPoint(const FString& InValue, double& OutValue);

	/** Parses a Text value in serialized form (eg, NSLOCTEXT(...) or INVTEXT(...)) or as plain text. */
	static UE_API FText ParseText(const FString& InValue);

	/**
	 * Parses an enumerator of InEnum from its name, display name, or value. For a flags enum, also parses a combination of flags, given as names
	 * separated by '|' or as a number. Returns false if the value isn't a value of InEnum.
	 */
	static UE_API bool ParseEnum(const FString& InValue, const UEnum* InEnum, int64& OutValue);

protected:
	/**
	 * Computes the node's result. InOperandValues has the serialized value of every operand, in order. Returns true and provides the result's
	 * serialized value in OutResult if the result could be computed; returns false if it couldn't (eg, an operand can't be parsed).
	 */
	virtual bool Evaluate(TConstArrayView<FString> InOperandValues, FString& OutResult) const PURE_VIRTUAL(UMovieGraphOperatorNode::Evaluate, return false;);

	/** Gets the value type of the operand at InIndex. */
	UE_API virtual EMovieGraphValueType GetOperandValueType(const int32 InIndex) const;

	/** Gets the value type object (for Enum operands) of the operand at InIndex. */
	UE_API virtual UObject* GetOperandValueTypeObject(const int32 InIndex) const;

	/** Gets the value type of the result. */
	UE_API virtual EMovieGraphValueType GetResultValueType() const;

	/** Gets the name of the operand pin for an index that is known to be valid. Defaults to A, B, C, and so on. */
	UE_API virtual FName GetOperandPinNameForIndex(const int32 InIndex) const;

#if WITH_EDITOR
	/** Gets the node's name as shown in the node creation menu and on the first line of the node's title. */
	virtual FText GetOperatorName() const PURE_VIRTUAL(UMovieGraphOperatorNode::GetOperatorName, return FText(););

	/**
	 * Gets the symbol or word used between operands (or before the operand, for single-operand nodes) when the node's title shows the operation,
	 * eg "AND" or "==".
	 */
	virtual FText GetOperatorSymbol() const PURE_VIRTUAL(UMovieGraphOperatorNode::GetOperatorSymbol, return FText(););
#endif

	/** Creates InNumOperands operands of the given type as default subobjects. Call from the constructor of each concrete node class. */
	UE_API void CreateDefaultOperands(const int32 InNumOperands, const EMovieGraphValueType InValueType);

	/** Changes the type of every operand (converting their values where possible), updates the pins, and breaks connections that no longer have compatible types. */
	UE_API void SetOperandValueTypes(const EMovieGraphValueType InValueType, UObject* InValueTypeObject);

private:
	/** Creates a new (non-default) operand container for the operand at InIndex. */
	UMovieGraphValueContainer* CreateOperand(const int32 InIndex);

	/** Adds or removes operands at the end, without validating InNumOperands. */
	void SetNumOperandsInternal(const int32 InNumOperands);

	/** Removes the operand at InIndex, without validating the index or the number of operands. */
	void RemoveOperandInternal(const int32 InIndex);

	/** Replaces any missing operand containers, eg, after load. */
	void EnsureValidOperands();

	/** Breaks the connections to operand pins whose type no longer matches the connected pin. Returns true if any connection was broken. */
	bool BreakIncompatibleOperandConnections();

#if WITH_EDITOR
	/** Gets the operand's value as shown in the node title: the pin's name if it is connected, otherwise its value. */
	FString GetOperandDescriptionForTitle(const int32 InIndex) const;
#endif

protected:
	/** The values of the operands, used for operands whose pins aren't connected. */
	UPROPERTY(EditAnywhere, Instanced, EditFixedSize, Category = "Inputs", meta = (ShowInnerProperties, FullyExpand = "true"))
	TArray<TObjectPtr<UMovieGraphValueContainer>> Operands;
};

#undef UE_API
