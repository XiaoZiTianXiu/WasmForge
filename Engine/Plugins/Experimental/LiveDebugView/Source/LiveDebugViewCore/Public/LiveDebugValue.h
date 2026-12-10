// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Math/Rotator.h"
#include "Math/Vector.h"
#include "Misc/TVariant.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"

class FJsonValue;
class FProperty;
class UObject;

namespace UE::LiveDebugView
{

/** Longest display text for a struct, container or history value before it's cut short with "...". */
inline constexpr int32 MaxDisplayStringLength = 160;

/** Text cut to MaxDisplayStringLength characters, with "..." appended when it was longer. */
LIVEDEBUGVIEWCORE_API FString TruncateForDisplay(FString Text);

/** In the same order as FValue's storage alternatives. */
enum class EValueType : uint8
{
	Null,
	Bool,
	Number,
	String,
	Vector,
	Rotator,
	Object,
	/** Points at reflected memory (a struct or container) that has no simpler representation. */
	PropertyRef
};

/**
 * Reflected memory with no simpler representation: a struct, a container or a fixed-size C array.
 * Only valid during the evaluation that produced it.
 */
struct FPropertyRef
{
	const FProperty* Property = nullptr;

	/** The value, or for a fixed-size array (bStaticArray) its first element. */
	const void* Value = nullptr;

	/** The whole of a fixed-size array (Property->ArrayDim elements), as opposed to one element of it. */
	bool bStaticArray = false;

	LIVEDEBUGVIEWCORE_API int32 GetStaticArrayNum() const;
	LIVEDEBUGVIEWCORE_API const void* GetStaticArrayElement(int32 Index) const;

	/**
	 * Hash of the value for telling changes apart. Containers hash their count and first elements only, except arrays
	 * of plain data, which hash all their bytes; a struct is exported whole, so containers inside it aren't bounded.
	 */
	LIVEDEBUGVIEWCORE_API uint64 HashContent() const;
};

/** The result of evaluating an expression against a row. */
struct FValue
{
	LIVEDEBUGVIEWCORE_API static FValue MakeNull();
	LIVEDEBUGVIEWCORE_API static FValue MakeBool(bool bInValue);
	LIVEDEBUGVIEWCORE_API static FValue MakeNumber(double InValue);
	LIVEDEBUGVIEWCORE_API static FValue MakeString(FString InValue);
	LIVEDEBUGVIEWCORE_API static FValue MakeVector(const FVector& InValue);
	LIVEDEBUGVIEWCORE_API static FValue MakeRotator(const FRotator& InValue);
	LIVEDEBUGVIEWCORE_API static FValue MakeObject(UObject* InObject);
	LIVEDEBUGVIEWCORE_API static FValue MakePropertyRef(const FProperty* InProperty, const void* InPropertyValue, bool bInStaticArray = false);

	/**
	 * Converts reflected property memory into the simplest value type; a fixed-size array becomes a PropertyRef to the
	 * whole array. With bDetach, structs and arrays become display strings that outlive the memory.
	 */
	LIVEDEBUGVIEWCORE_API static FValue FromProperty(const FProperty* InProperty, const void* InPropertyValue, bool bDetach);

	/** Like FromProperty, for a single element: ignores the property's ArrayDim. */
	LIVEDEBUGVIEWCORE_API static FValue FromElement(const FProperty* InProperty, const void* InElementValue, bool bDetach);

	EValueType GetType() const
	{
		return static_cast<EValueType>(Storage.GetIndex());
	}

	LIVEDEBUGVIEWCORE_API bool IsNull() const;
	LIVEDEBUGVIEWCORE_API bool IsTruthy() const;

	/** The object for Object values (null once it's destroyed), otherwise null. */
	LIVEDEBUGVIEWCORE_API UObject* GetObject() const;

	const FString* TryGetString() const
	{
		return Storage.TryGet<FString>();
	}

	const FVector* TryGetVector() const
	{
		return Storage.TryGet<FVector>();
	}

	const FRotator* TryGetRotator() const
	{
		return Storage.TryGet<FRotator>();
	}

	const FPropertyRef* TryGetPropertyRef() const
	{
		return Storage.TryGet<FPropertyRef>();
	}

	/** Copies out of reflected memory so the value is safe to keep after evaluation. */
	LIVEDEBUGVIEWCORE_API FValue Detach() const;

	/** Numbers as-is; bools as 1 or 0. */
	LIVEDEBUGVIEWCORE_API bool TryGetNumber(double& OutNumber) const;

	/** Vectors as-is; actors and scene components as their world location, other components as their owner's. */
	LIVEDEBUGVIEWCORE_API bool TryGetLocation(FVector& OutLocation) const;

	/** Non-zero vectors normalized; rotators and actors/scene components as their forward direction. */
	LIVEDEBUGVIEWCORE_API bool TryGetDirection(FVector& OutDirection) const;

	/**
	 * @param Format optional printf-style number format, e.g. "%.1f m": one f, d or i conversion with optional flags,
	 * width and precision (at most 6); "%%" is a literal percent sign. Unlike printf, "%f" without a precision shows 2
	 * decimals; precision on "%d"/"%i" zero-pads to that many digits.
	 */
	LIVEDEBUGVIEWCORE_API FString ToDisplayString(const FString& Format = FString()) const;

	/** Non-finite numbers become the strings "NaN", "inf" and "-inf", which JSON can't represent as numbers. */
	LIVEDEBUGVIEWCORE_API TSharedPtr<FJsonValue> ToJson() const;

	/** For text detached from reflected memory, a hash of the content it summarizes (e.g. "[3 items]"); otherwise 0. */
	uint64 GetContentHash() const
	{
		return ContentHash;
	}

private:
	/** Display text for the reflected memory, keeping its content hash. */
	static FValue MakeDetached(const FPropertyRef& Ref);

	TVariant<FEmptyVariantState, bool, double, FString, FVector, FRotator, TWeakObjectPtr<UObject>, FPropertyRef> Storage;
	uint64 ContentHash = 0;
};

} // namespace UE::LiveDebugView
