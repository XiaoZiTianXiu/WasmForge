// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/Nodes/MovieGraphOperatorNode.h"

#include "MovieGraphComparisonNodes.generated.h"

#define UE_API MOVIERENDERPIPELINECORE_API

/** How the two inputs of a comparison node relate to each other. */
enum class EMovieGraphComparisonResult : uint8
{
	/** A is less than B. */
	Less,

	/** A is equal to B. */
	Equal,

	/** A is greater than B. */
	Greater,

	/** A and B are not equal, and have no order (eg, two different strings, or a NaN). */
	Unordered
};

/**
 * Base class for nodes that compare two inputs (A and B) of the same type and output a Bool. The type of the inputs is chosen with SetDataType()
 * (or Data Type in the Details panel).
 */
UCLASS(MinimalAPI, Abstract)
class UMovieGraphComparisonNode : public UMovieGraphOperatorNode
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	UE_API virtual FText GetMenuCategory() const override;
	UE_API virtual TArray<TPair<FName, UClass*>> GetHiddenProperties() const override;
#endif

	/** Only the inputs can change type, so this adopts the type of a non-branch output pin whose type is supported (see IsDataTypeSupported()). */
	UE_API virtual bool CanAdoptPinType(const UMovieGraphPin* InPin) const override;
	UE_API virtual bool AdoptPinType(const UMovieGraphPin* InPin) override;

	/**
	 * Sets the type of both inputs. If the type changes, the values set on the node are converted to the new type where possible (otherwise
	 * reset), and connections whose type no longer matches are broken. See IsDataTypeSupported() for the supported types. For Enum, InValueTypeObject must be the enum; for the other types it must be null.
	 *
	 * Raises a script error, and changes nothing, if the type is not supported or InValueTypeObject does not match it.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API void SetDataType(const EMovieGraphValueType InValueType, UObject* InValueTypeObject = nullptr);

	/** Gets the type of the inputs. */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API EMovieGraphValueType GetDataType() const;

	/** Gets the enum used by the inputs if the data type is Enum, otherwise null. */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API UObject* GetDataTypeObject() const;

	/**
	 * Determines if the node can compare inputs of the given type. Equal and Not Equal support Bool, Byte, Int32, Int64, Float, Double, Name, String,
	 * Text, and Enum. Less, Less Equal, Greater, and Greater Equal support the numeric types: Byte, Int32, Int64, Float, and Double.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API bool IsDataTypeSupported(const EMovieGraphValueType InValueType) const;

	/**
	 * Whether String and Text inputs are compared case sensitively. Text inputs are compared with the current culture's rules (FText::EqualTo()
	 * and FText::EqualToCaseIgnored()), which can treat strings that differ as equal. Name inputs are always compared case insensitively.
	 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Comparison", meta = (EditCondition = "DataType == EMovieGraphValueType::String || DataType == EMovieGraphValueType::Text", EditConditionHides))
	bool bCaseSensitive = false;

	/** Float and Double inputs that differ by no more than this amount are considered equal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Comparison", meta = (ClampMin = "0.0", UIMin = "0.0", EditCondition = "DataType == EMovieGraphValueType::Float || DataType == EMovieGraphValueType::Double", EditConditionHides))
	double ErrorTolerance = 1.e-6;

protected:
	//~ Begin UMovieGraphOperatorNode interface
	UE_API virtual bool Evaluate(TConstArrayView<FString> InOperandValues, FString& OutResult) const override;
	UE_API virtual EMovieGraphValueType GetOperandValueType(const int32 InIndex) const override;
	UE_API virtual UObject* GetOperandValueTypeObject(const int32 InIndex) const override;
	//~ End UMovieGraphOperatorNode interface

	/** Determines if the node only tests for (in)equality, rather than ordering its inputs. Equality nodes support non-numeric types and use the error tolerance. */
	UE_API virtual bool IsEqualityComparison() const;

	/** Determines the node's result from how its inputs compare. */
	virtual bool IsTrueForComparisonResult(const EMovieGraphComparisonResult InComparisonResult) const PURE_VIRTUAL(UMovieGraphComparisonNode::IsTrueForComparisonResult, return false;);

	/** Sets the initial data type and creates the inputs. Call from the constructor of each concrete node class. */
	UE_API void InitializeDataType(const EMovieGraphValueType InValueType);

private:
	/** Compares the serialized values of A and B. Returns false if either can't be parsed as the data type. */
	bool CompareValues(const FString& InA, const FString& InB, EMovieGraphComparisonResult& OutComparisonResult) const;

protected:
	/** The type of the inputs. */
	UPROPERTY()
	EMovieGraphValueType DataType = EMovieGraphValueType::Int32;

	/** The enum used by the inputs if DataType is Enum. */
	UPROPERTY()
	TObjectPtr<UObject> DataTypeObject;
};

/** Outputs true if A is equal to B. New nodes compare Strings. */
UCLASS(MinimalAPI)
class UMovieGraphEqualNode : public UMovieGraphComparisonNode
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphEqualNode();

#if WITH_EDITOR
	UE_API virtual FText GetKeywords() const override;
#endif

protected:
	UE_API virtual bool IsEqualityComparison() const override;
	UE_API virtual bool IsTrueForComparisonResult(const EMovieGraphComparisonResult InComparisonResult) const override;
#if WITH_EDITOR
	UE_API virtual FText GetOperatorName() const override;
	UE_API virtual FText GetOperatorSymbol() const override;
#endif
};

/** Outputs true if A is not equal to B. New nodes compare Strings. */
UCLASS(MinimalAPI)
class UMovieGraphNotEqualNode : public UMovieGraphComparisonNode
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphNotEqualNode();

#if WITH_EDITOR
	UE_API virtual FText GetKeywords() const override;
#endif

protected:
	UE_API virtual bool IsEqualityComparison() const override;
	UE_API virtual bool IsTrueForComparisonResult(const EMovieGraphComparisonResult InComparisonResult) const override;
#if WITH_EDITOR
	UE_API virtual FText GetOperatorName() const override;
	UE_API virtual FText GetOperatorSymbol() const override;
#endif
};

/** Outputs true if A is less than B. New nodes compare Int32s. */
UCLASS(MinimalAPI)
class UMovieGraphLessNode : public UMovieGraphComparisonNode
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphLessNode();

#if WITH_EDITOR
	UE_API virtual FText GetKeywords() const override;
#endif

protected:
	UE_API virtual bool IsTrueForComparisonResult(const EMovieGraphComparisonResult InComparisonResult) const override;
#if WITH_EDITOR
	UE_API virtual FText GetOperatorName() const override;
	UE_API virtual FText GetOperatorSymbol() const override;
#endif
};

/** Outputs true if A is less than or equal to B. New nodes compare Int32s. */
UCLASS(MinimalAPI)
class UMovieGraphLessEqualNode : public UMovieGraphComparisonNode
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphLessEqualNode();

#if WITH_EDITOR
	UE_API virtual FText GetKeywords() const override;
#endif

protected:
	UE_API virtual bool IsTrueForComparisonResult(const EMovieGraphComparisonResult InComparisonResult) const override;
#if WITH_EDITOR
	UE_API virtual FText GetOperatorName() const override;
	UE_API virtual FText GetOperatorSymbol() const override;
#endif
};

/** Outputs true if A is greater than B. New nodes compare Int32s. */
UCLASS(MinimalAPI)
class UMovieGraphGreaterNode : public UMovieGraphComparisonNode
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphGreaterNode();

#if WITH_EDITOR
	UE_API virtual FText GetKeywords() const override;
#endif

protected:
	UE_API virtual bool IsTrueForComparisonResult(const EMovieGraphComparisonResult InComparisonResult) const override;
#if WITH_EDITOR
	UE_API virtual FText GetOperatorName() const override;
	UE_API virtual FText GetOperatorSymbol() const override;
#endif
};

/** Outputs true if A is greater than or equal to B. New nodes compare Int32s. */
UCLASS(MinimalAPI)
class UMovieGraphGreaterEqualNode : public UMovieGraphComparisonNode
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphGreaterEqualNode();

#if WITH_EDITOR
	UE_API virtual FText GetKeywords() const override;
#endif

protected:
	UE_API virtual bool IsTrueForComparisonResult(const EMovieGraphComparisonResult InComparisonResult) const override;
#if WITH_EDITOR
	UE_API virtual FText GetOperatorName() const override;
	UE_API virtual FText GetOperatorSymbol() const override;
#endif
};

#undef UE_API
