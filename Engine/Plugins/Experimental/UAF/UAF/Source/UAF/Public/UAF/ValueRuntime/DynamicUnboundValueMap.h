// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "StructUtils/StructView.h"
#include "UAF/ValueRuntime/UnboundValueMap.h"

#define UE_API UAF_API

namespace UE::UAF
{
	class FDynamicUnboundValueMapIterator;
	class FDynamicUnboundValueMapConstIterator;

	// Alternative to the typed TUnboundValueMaps where the implementation uses the underlying USTRUCT for basic operations.
	class FDynamicUnboundValueMap : public FUnboundValueMap
	{
	public:
		// Returns a copy of this map using the specified allocator
		[[nodiscard]] virtual UE_API FUnboundValueMap* Duplicate(FReallocFun InReallocFun) const override;

		// Copies the content of this map into another
		// Both must have matching value types
		virtual UE_API void CopyTo(FUnboundValueMap& Other) const override;

		// Adds a new mapping, sets the value using the provided setter, O(logN)
		// Returns whether or not we inserted (we can fail if a value with that name already exists)
		// The value setter (and/or caller) is responsible for validating the value type
		virtual UE_API bool AddWithSetter(FName Name, const TFunctionRef<void(const UScriptStruct* ValueType, uint8* OutValuePtr)>& ValueSetter) override;

		// Gets a value at the specified index using a value getter function, O(1)
		// The value getter (and/or caller) is responsible for validating the value type
		virtual UE_API void GetValueWithGetter(int32 Index, const TFunctionRef<void(const UScriptStruct* ValueType, const uint8* ValuePtr)>& ValueGetter) const override;
		
		// Adds a new mapping using a struct view, O(logN)
		// Returns whether or not we inserted (fails if name already exists)
		UE_API bool Add(FName Name, FConstStructView Value);

		// Adds a new mapping at the end of the map, must be sorted, O(1)
		// Returns false if the name doesn't belong at the end
		UE_API bool Append(FName Name, FConstStructView Value);
		UE_API bool AppendWithSetter(FName Name, const TFunctionRef<void(const UScriptStruct* ValueType, uint8* OutValuePtr)>& ValueSetter);

		// Removes a mapping, O(logN)
		// Returns whether or not we removed the value (we can fail if the name isn't found)
		UE_API bool Remove(FName Name);

		// Removes a mapping, O(1)
		UE_API void RemoveAt(int32 Index);
		
		// Empties the map while preserving its reserved capacity
		virtual UE_API void Reset() override;

		// Finds a mapping and returns a pointer to it or nullptr if not found, O(logN)
		[[nodiscard]] UE_API uint8* Find(FName Name);
		[[nodiscard]] UE_API const uint8* Find(FName Name) const;

		// Returns a struct view for the value at the specified index, O(1)
		[[nodiscard]] UE_API FConstStructView GetValueView(int32 Index) const;
		[[nodiscard]] UE_API FStructView GetMutableValueView(int32 Index);

		// Initializes the mapping from sorted inputs, O(N)
		UE_API void SetSorted(int32 InNumValues, const TFunctionRef<FName(int32)>& GetNamePredicate, const TFunctionRef<FConstStructView(int32)>& GetValuePredicate);

		// Initializes the mapping from unsorted inputs, O(NlogN)
		UE_API void SetUnsorted(int32 InNumValues, const TFunctionRef<FName(int32)>& GetNamePredicate, const TFunctionRef<FConstStructView(int32)>& GetValuePredicate);

		// Iterators
		using FIterator = FDynamicUnboundValueMapIterator;
		using FConstIterator = FDynamicUnboundValueMapConstIterator;

		// Returns an iterator over all name/value pairs contained within, sorted by their name
		[[nodiscard]] UE_API FIterator CreateIterator();
		[[nodiscard]] UE_API FConstIterator CreateConstIterator() const;

	protected:
		// Constructs a map
		UE_API FDynamicUnboundValueMap(UScriptStruct* InValueType, FReallocFun InReallocFun);

		// Destroys the map and frees its memory
		UE_API ~FDynamicUnboundValueMap();

		UE_API void Grow();

		[[nodiscard]] UE_API int32 GetValuesOffset() const;

		// Returns a pointer to the start of the values
		[[nodiscard]] UE_API uint8* GetValues();
		[[nodiscard]] UE_API const uint8* GetValues() const;

		int32 ElementSize = 0;
		int32 ElementAlignment = 0;

		friend UE_API FDynamicUnboundValueMap* MakeDynamicUnboundValueMap(UScriptStruct* ValueType, FReallocFun InReallocFun);
		friend FDynamicUnboundValueMapIterator;
		friend FDynamicUnboundValueMapConstIterator;
	};

	// A mutable iterator over all name/value pairs within a FDynamicUnboundValueMap
	class FDynamicUnboundValueMapIterator
	{
	public:
		FDynamicUnboundValueMapIterator() = default;

		explicit FDynamicUnboundValueMapIterator(FDynamicUnboundValueMap& Map)
			: NamePtr(Map.GetNames())
			, ValuePtr(Map.GetValues())
			, NameEndPtr(Map.GetNames() + Map.Num())
			, ElementSize(Map.ElementSize)
		{
		}

		FDynamicUnboundValueMapIterator& operator++()
		{
			++NamePtr;
			ValuePtr += ElementSize;
			return *this;
		}

		[[nodiscard]] explicit operator bool() const { return NamePtr != NameEndPtr; }

		[[nodiscard]] FName GetName() const { return *NamePtr; }
		[[nodiscard]] uint8* GetValue() const { return ValuePtr; }

	private:
		FName* NamePtr = nullptr;
		uint8* ValuePtr = nullptr;
		FName* NameEndPtr = nullptr;
		int32 ElementSize = 0;
	};

	// A const iterator over all name/value pairs within a FDynamicUnboundValueMap
	class FDynamicUnboundValueMapConstIterator
	{
	public:
		FDynamicUnboundValueMapConstIterator() = default;

		explicit FDynamicUnboundValueMapConstIterator(const FDynamicUnboundValueMap& Map)
			: NamePtr(Map.GetNames())
			, ValuePtr(Map.GetValues())
			, NameEndPtr(Map.GetNames() + Map.Num())
			, ElementSize(Map.ElementSize)
		{
		}

		FDynamicUnboundValueMapConstIterator& operator++()
		{
			++NamePtr;
			ValuePtr += ElementSize;
			return *this;
		}

		[[nodiscard]] explicit operator bool() const { return NamePtr != NameEndPtr; }

		[[nodiscard]] FName GetName() const { return *NamePtr; }
		[[nodiscard]] const uint8* GetValue() const { return ValuePtr; }

	private:
		const FName* NamePtr = nullptr;
		const uint8* ValuePtr = nullptr;
		const FName* NameEndPtr = nullptr;
		int32 ElementSize = 0;
	};

	UAF_API FDynamicUnboundValueMap* MakeDynamicUnboundValueMap(UScriptStruct* ValueType, FReallocFun InReallocFun);
}

#undef UE_API
