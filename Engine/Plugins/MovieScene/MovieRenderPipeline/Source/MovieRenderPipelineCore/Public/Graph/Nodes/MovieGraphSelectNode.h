// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Graph/MovieGraphNode.h"

#include "MovieGraphSelectNode.generated.h"

#define UE_API MOVIERENDERPIPELINECORE_API

/** A node which creates a condition that selects from a set of input branches. */
UCLASS(MinimalAPI)
class UMovieGraphSelectNode : public UMovieGraphNode
{
	GENERATED_BODY()

public:
	UE_API UMovieGraphSelectNode();

	UE_API virtual TArray<FMovieGraphPinProperties> GetInputPinProperties() const override;
	UE_API virtual TArray<FMovieGraphPinProperties> GetOutputPinProperties() const override;
	UE_API virtual TArray<UMovieGraphPin*> EvaluatePinsToFollow(FMovieGraphEvaluationContext& InContext) const override;

	/**
	 * Sets the data type for the select options and selected option (note that their data will be reset when this
	 * is called). The node's pins are updated to match the new type.
	 *
	 * The supported types are Bool, Byte, Int32, Int64, Name, String, Text, and Enum (see IsDataTypeSupported()). For Enum,
	 * InValueTypeObject must be the enum; for the other types it must be null.
	 *
	 * Raises a script error, and changes nothing, if the type is not supported or InValueTypeObject does not match it.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API void SetDataType(const EMovieGraphValueType ValueType, UObject* InValueTypeObject = nullptr);

	/**
	 * Replaces the node's options and updates its pins, creating one branch pin per option. Each string is one option's value
	 * for the current data type (see SetDataType()): "true" or "false" for Bool, a whole number for Byte, Int32, and Int64,
	 * the text itself for Name, String, and Text, and the enumerator's name or display name for Enum. Enum values must be in [0, 255].
	 * Generated pin names must be unique (case-insensitively), shorter than NAME_SIZE, and cannot be "Default" or "Selected Option".
	 * Reordering options preserves their existing pin connections.
	 *
	 * Raises a script error, and changes nothing, if any value or generated pin name is invalid.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API void SetOptions(const TArray<FString>& InOptions);

	/**
	 * Gets the node's options, one string per option, in the format SetOptions() takes (enums use the enumerator's name). Option pins are
	 * named after the option's value; for enums, the pin uses the enumerator's display name.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API TArray<FString> GetOptions() const;

	/**
	 * Sets the value that chooses which option's branch to follow, in the same format as SetOptions(). If the value doesn't match any
	 * option, the Default branch is followed. If the Selected Option pin is connected, the connected value is used instead.
	 * Enum values must be in [0, 255].
	 *
	 * Raises a script error, and changes nothing, if the string is not a valid value for the data type.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API void SetSelectedOption(const FString& InSelectedOption);

	/**
	 * Gets the selected option set on the node (see SetSelectedOption()), in the format GetOptions() uses. If the Selected Option pin is
	 * connected, the connected value is used during evaluation instead of this one.
	 */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API FString GetSelectedOption() const;

	/** Determines if the select node can use the given data type (see SetDataType()). */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	static UE_API bool IsDataTypeSupported(const EMovieGraphValueType InValueType);

	/** Gets the data type that the select node is currently using. */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API EMovieGraphValueType GetValueType() const;

	/** Gets the value type object associated with the value type currently set (if any). */
	UFUNCTION(meta = (PythonCallable), Category = "Movie Graph")
	UE_API const UObject* GetValueTypeObject() const;

#if WITH_EDITOR
	UE_API virtual FText GetNodeTitle(const bool bGetDescriptive = false) const override;
	UE_API virtual FText GetMenuCategory() const override;
	UE_API virtual FText GetKeywords() const override;
	UE_API virtual FLinearColor GetNodeTitleColor() const override;
	UE_API virtual FSlateIcon GetIconAndTint(FLinearColor& OutColor) const override;

	//~ Begin UObject interface
	UE_API virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	//~ End UObject interface
#endif

private:
	/** The options that are available on the node. */
	UPROPERTY(EditAnywhere, Instanced, Category = "Options", meta=(ShowInnerProperties, FullyExpand="true"))
	TObjectPtr<UMovieGraphValueContainer> SelectOptions;

	/** The currently selected option. */
	UPROPERTY(EditAnywhere, Instanced, Category = "Options", meta=(ShowInnerProperties, FullyExpand="true"))
	TObjectPtr<UMovieGraphValueContainer> SelectedOption;
};

#undef UE_API
