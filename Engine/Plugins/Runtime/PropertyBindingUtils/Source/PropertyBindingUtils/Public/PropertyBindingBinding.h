// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PropertyBindingPath.h"
#include "PropertyBindingBinding.generated.h"

/**
 * Representation of a property binding.
 *
 * Subclasses override GetSourceDataHandleStruct() to expose the consumer-specific source-data-handle struct
 * (StateTree, Mass, ...). The base implementation returns an empty view.
 */
USTRUCT(BlueprintType)
struct FPropertyBindingBinding
{
	GENERATED_BODY()

	FPropertyBindingBinding() = default;
	
	FPropertyBindingBinding(const FPropertyBindingPath& InSourcePath, const FPropertyBindingPath& InTargetPath)
		: SourcePropertyPath(InSourcePath)
		, TargetPropertyPath(InTargetPath)
	{
	}

	FPropertyBindingBinding(const FPropertyBindingBinding& Other)
		: SourcePropertyPath(Other.SourcePropertyPath)
		, TargetPropertyPath(Other.TargetPropertyPath)
#if WITH_EDITOR
		, PropertyFunctionNode(Other.PropertyFunctionNode)
#endif
	{
	}

	FPropertyBindingBinding& operator=(const FPropertyBindingBinding& Other)
	{
		if (this == &Other)
		{
			return *this;
		}
		SourcePropertyPath = Other.SourcePropertyPath;
		TargetPropertyPath = Other.TargetPropertyPath;
#if WITH_EDITOR
		PropertyFunctionNode = Other.PropertyFunctionNode;
#endif
		return *this;
	}

	FPropertyBindingBinding(FPropertyBindingBinding&& Other)
		: SourcePropertyPath(MoveTemp(Other.SourcePropertyPath))
		, TargetPropertyPath(MoveTemp(Other.TargetPropertyPath))
#if WITH_EDITOR
		, PropertyFunctionNode(MoveTemp(Other.PropertyFunctionNode))
#endif
	{
	}

	FPropertyBindingBinding& operator=(FPropertyBindingBinding&& Other)
	{
		if (this == &Other)
		{
			return *this;
		}
		SourcePropertyPath = MoveTemp(Other.SourcePropertyPath);
		TargetPropertyPath = MoveTemp(Other.TargetPropertyPath);
#if WITH_EDITOR
		PropertyFunctionNode = MoveTemp(Other.PropertyFunctionNode);
#endif
		return *this;
	}

#if WITH_EDITOR
	FPropertyBindingBinding(FConstStructView InFunctionNodeStruct, const FPropertyBindingPath& InSourcePath, const FPropertyBindingPath& InTargetPath)
		: SourcePropertyPath(InSourcePath)
		, TargetPropertyPath(InTargetPath)
		, PropertyFunctionNode(InFunctionNodeStruct)
	{
	}
#endif

	virtual ~FPropertyBindingBinding() = default;

	const FPropertyBindingPath& GetSourcePath() const
	{
		return SourcePropertyPath;
	}

	const FPropertyBindingPath& GetTargetPath() const
	{
		return TargetPropertyPath;
	}

	FPropertyBindingPath& GetMutableSourcePath()
	{
		return SourcePropertyPath;
	}

	FPropertyBindingPath& GetMutableTargetPath()
	{
		return TargetPropertyPath;
	}

	/** Subclasses override to return their consumer-specific source-data-handle struct. */
	virtual FConstStructView GetSourceDataHandleStruct() const { return {}; }

#if WITH_EDITOR
	FConstStructView GetPropertyFunctionNode() const
	{
		return FConstStructView(PropertyFunctionNode);
	}

	FStructView GetMutablePropertyFunctionNode()
	{
		return FStructView(PropertyFunctionNode);
	}
#endif // WITH_EDITOR

	PROPERTYBINDINGUTILS_API FString ToString() const;

protected:
	/** Source property path of the binding. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Bindings")
	FPropertyBindingPath SourcePropertyPath;

	/** Target property path of the binding. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Bindings")
	FPropertyBindingPath TargetPropertyPath;

#if WITH_EDITORONLY_DATA
	/**	Instance of bound PropertyFunction. */
	UPROPERTY(VisibleAnywhere, Category = "Bindings")
	FInstancedStruct PropertyFunctionNode;
#endif // WITH_EDITORONLY_DATA
};


namespace UE::PropertyBinding
{
	extern PROPERTYBINDINGUTILS_API FString GetDescriptorAndPathAsString(const FPropertyBindingBindableStructDescriptor& InDescriptor, const FPropertyBindingPath& InPath);
}
