// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/ValueRuntime/IndirectAllocator.h"

namespace UE::UAF
{
	/**
	 * TUAFCoWRef
	 *
	 * A reference to a value type that performs Copy-on-Write.
	 * A reference is never invalid, it must always be constructed from valid data. The one exception is a
	 * reference that has been moved from: it is left empty and accessing its value is a programming error.
	 *
	 * A CoW Reference tracks 3 things:
	 *   - A pointer to an allocated value
	 *   - Whether or not it owns the allocated memory (if we own it, the reference is unique)
	 *   - Whether or not the reference is immutable
	 * 
	 * For performance reasons, this tracking is performed using a single pointer where the bottom two bits
	 * are used to store our metadata. We thus require an alignment of 4 bytes for all allocations.
	 * 
	 * Mutability is enforced at runtime not through the type system (e.g. with 'const').
	 * The specified allocator will be used when a copy is made and memory is owned by the reference.
	 *
	 * Copying or assigning a reference is shallow: both references end up pointing at the same value.
	 * A copy never owns the memory it points to and is always immutable, ensuring that any attempt to
	 * write through it performs a Copy-on-Write. It is the responsibility of the caller to ensure that
	 * the value outlives every shallow copy that references it. Use TUAFCoWRef::MakeCopy() to
	 * explicitly perform a deep copy of the value instead.
	 *
	 * Every accessor is safe to call on any reference, whatever its mutability. Pick one based on
	 * whether you intend to write, and on whether you can afford a Copy-on-Write:
	 *   - TUAFCoWRef::Get() grants read access and never copies.
	 *   - TUAFCoWRef::GetMutable() grants write access, first upgrading the reference if it is immutable,
	 *     which copies when we do not already own the value.
	 *   - TUAFCoWRef::TryGetMutable() grants write access only when it is already free to do so,
	 *     returning nullptr rather than copying.
	 *
	 * Note that write access does not by itself mean the write is private to this reference. A reference
	 * made mutable by MakeMutable() aliases a value somebody else owns, and writing through it is meant to
	 * be observable by that owner. Only the immutable case has to fork, which is what makes writing through
	 * a copy or an immutable reference safe.
	 *
	 * Mutability is acquired lazily, at the moment a write is actually asked for. There is deliberately
	 * no way to upgrade a reference ahead of that: validate through Get() and call GetMutable() at the
	 * point of first write, so that a code path which bails out early never pays for a copy.
	 *
	 * A Copy-on-Write repoints this reference at a freshly allocated value and leaves the original one
	 * alive for whoever else still references it. Anything obtained from the reference beforehand, such
	 * as a const reference from Get() or a pointer into the value, therefore keeps observing the
	 * original and will not see subsequent writes. Acquire those after the last possible upgrade, or
	 * re-acquire them from the reference once the upgrade has happened. The copy is made with the value's
	 * own copy constructor, so anything a lookup found before the upgrade can still be found after it.
	 *
	 * Two allocators are supported: FDefaultAllocator and TMemStackAllocator.
	 */
	template<class ValueType, class AllocatorType = FDefaultAllocator>
	class TUAFCoWRef
	{
	public:
		// Constructs a new mutable reference from the specified value by performing a move of the input.
		// The reference will be unique as its memory will be owned by us.
		[[nodiscard]] static TUAFCoWRef<ValueType, AllocatorType> MakeFrom(ValueType&& Value);

		// Constructs a new mutable reference from the specified value pointer.
		// The reference will not be unique as its memory will not be owned by us.
		[[nodiscard]] static TUAFCoWRef<ValueType, AllocatorType> MakeMutable(ValueType* ValuePtr);

		// Constructs a new immutable reference from the specified value pointer.
		// The reference will not be unique as its memory will not be owned by us.
		[[nodiscard]] static TUAFCoWRef<ValueType, AllocatorType> MakeImmutable(const ValueType* ValuePtr);

		// Constructs a new immutable reference from the specified CoW reference.
		// The reference will not be unique as its memory will not be owned by us.
		template<class OtherAllocatorType>
		[[nodiscard]] static TUAFCoWRef<ValueType, AllocatorType> MakeImmutable(const TUAFCoWRef<ValueType, OtherAllocatorType>& Other);

		// Constructs a new mutable reference by performing a deep copy of the value referenced by the input.
		// The reference will be unique as its memory will be owned by us.
		template<class OtherAllocatorType>
		[[nodiscard]] static TUAFCoWRef<ValueType, AllocatorType> MakeCopy(const TUAFCoWRef<ValueType, OtherAllocatorType>& Other);

		// Constructs a new immutable reference that points to the same value as the input reference.
		// The reference will not be unique as its memory will not be owned by us.
		TUAFCoWRef(const TUAFCoWRef<ValueType, AllocatorType>& Other);

		// Constructs a new immutable reference that points to the same value as the input reference.
		// The reference will not be unique as its memory will not be owned by us.
		template<class OtherAllocatorType>
		TUAFCoWRef(const TUAFCoWRef<ValueType, OtherAllocatorType>& Other);

		// Move a reference into another
		TUAFCoWRef(TUAFCoWRef<ValueType, AllocatorType>&& Other);

		// Destroys the current reference
		// If it owned the memory within, it is freed
		~TUAFCoWRef();
		
		// Assign an immutable reference that points to the same value as the input reference.
		// The reference will not be unique as its memory will not be owned by us.
		TUAFCoWRef<ValueType, AllocatorType>& operator=(const TUAFCoWRef<ValueType, AllocatorType>& Other);

		// Assign an immutable reference that points to the same value as the input reference.
		// The reference will not be unique as its memory will not be owned by us.
		template<class OtherAllocatorType>
		TUAFCoWRef<ValueType, AllocatorType>& operator=(const TUAFCoWRef<ValueType, OtherAllocatorType>& Other);

		// Move assign a reference into another
		TUAFCoWRef<ValueType, AllocatorType>& operator=(TUAFCoWRef<ValueType, AllocatorType>&& Other);

		// Move assign a value into a reference by performing a move of the input.
		// The reference will be unique as its memory will be owned by us.
		// The input may be the value this reference already points to.
		TUAFCoWRef<ValueType, AllocatorType>& operator=(ValueType&& Value);

		// Returns an immutable reference to the value contained within
		[[nodiscard]] const ValueType& Get() const;

		// Returns a mutable reference to the value contained within
		// Ensures that this reference is mutable first, which performs a copy (Copy-on-Write) if it was
		// immutable and we do not own the memory. Always succeeds, but may allocate and copy the value.
		// Use TryGetMutable() when that copy cost is not acceptable
		[[nodiscard]] ValueType& GetMutable() &;

		// Returns a mutable pointer to the value contained within if this reference is already mutable,
		// nullptr otherwise. Never copies and never upgrades the reference
		[[nodiscard]] ValueType* TryGetMutable() &;

		// Writing through a temporary is always a mistake: if the temporary owns its memory, the value it
		// was written into is destroyed at the end of the full expression and the write is silently lost
		ValueType& GetMutable() && = delete;
		ValueType* TryGetMutable() && = delete;

		// Returns whether or not this reference is mutable
		[[nodiscard]] bool IsMutable() const;

		// Returns whether or not this reference is unique
		// A reference is unique if we own its memory
		[[nodiscard]] bool IsUnique() const;

	private:
		static constexpr uintptr_t VALUE_PTR_MASK = static_cast<uintptr_t>(~0x0llu & ~0x03llu);
		static constexpr uintptr_t FLAGS_MASK = 0x03llu;
		static constexpr uintptr_t IS_MUTABLE_FLAG_BIT = 0x02llu;
		static constexpr uintptr_t OWNS_MEMORY_FLAG_BIT = 0x01llu;

		// Disable construction of empty references
		TUAFCoWRef() = default;

		ValueType* GetValuePtr();
		const ValueType* GetValuePtr() const;

		// Destroys the value and frees its memory if we own it
		// Leaves ValuePtrAndFlags untouched, callers are expected to overwrite it
		void ReleaseOwnedMemory();

		// Stores a pointer to a value and 2 flags in the LSBs
		uintptr_t ValuePtrAndFlags = 0;
	};

	// Selects which of several candidates to write into, preferring the one whose eventual GetMutable() is
	// cheapest: a mutable candidate costs nothing, one that already owns its value costs only a flag flip,
	// and otherwise the write has to copy whichever candidate we pick, so Arg1 is returned.
	// Writing through any candidate is already safe, so this only ever decides what the write will cost.
	// Nothing is upgraded here, the chosen reference still acquires mutability lazily on first write.
	template<class ValueType, class AllocatorType>
	TUAFCoWRef<ValueType, AllocatorType>& FindMutableCoWRef(TUAFCoWRef<ValueType, AllocatorType>& Arg0, TUAFCoWRef<ValueType, AllocatorType>& Arg1);

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	template<class ValueType, class AllocatorType>
	inline TUAFCoWRef<ValueType, AllocatorType> TUAFCoWRef<ValueType, AllocatorType>::MakeFrom(ValueType&& Value)
	{
		TUAFCoWRef<ValueType, AllocatorType> Result;

		uint8* CopyPtr = FAllocatorTypeTrait<AllocatorType>::Realloc(nullptr, 0, sizeof(ValueType));
		new(CopyPtr) ValueType(MoveTemp(Value));

		Result.ValuePtrAndFlags = reinterpret_cast<uintptr_t>(CopyPtr);
		checkf((Result.ValuePtrAndFlags & FLAGS_MASK) == 0, TEXT("Pointer must be aligned to 4 bytes to support CoW."));
		Result.ValuePtrAndFlags |= IS_MUTABLE_FLAG_BIT;
		Result.ValuePtrAndFlags |= OWNS_MEMORY_FLAG_BIT;

		return Result;
	}

	template<class ValueType, class AllocatorType>
	inline TUAFCoWRef<ValueType, AllocatorType> TUAFCoWRef<ValueType, AllocatorType>::MakeMutable(ValueType* ValuePtr)
	{
		checkf(ValuePtr != nullptr, TEXT("Cannot create a CoW reference from a null pointer."));

		TUAFCoWRef<ValueType, AllocatorType> Result;

		Result.ValuePtrAndFlags = reinterpret_cast<uintptr_t>(ValuePtr);
		checkf((Result.ValuePtrAndFlags & FLAGS_MASK) == 0, TEXT("Pointer must be aligned to 4 bytes to support CoW."));
		Result.ValuePtrAndFlags |= IS_MUTABLE_FLAG_BIT;

		return Result;
	}

	template<class ValueType, class AllocatorType>
	inline TUAFCoWRef<ValueType, AllocatorType> TUAFCoWRef<ValueType, AllocatorType>::MakeImmutable(const ValueType* ValuePtr)
	{
		checkf(ValuePtr != nullptr, TEXT("Cannot create a CoW reference from a null pointer."));

		TUAFCoWRef<ValueType, AllocatorType> Result;

		Result.ValuePtrAndFlags = reinterpret_cast<uintptr_t>(ValuePtr);
		checkf((Result.ValuePtrAndFlags & FLAGS_MASK) == 0, TEXT("Pointer must be aligned to 4 bytes to support CoW."));

		return Result;
	}

	template<class ValueType, class AllocatorType>
	template<class OtherAllocatorType>
	inline TUAFCoWRef<ValueType, AllocatorType> TUAFCoWRef<ValueType, AllocatorType>::MakeImmutable(const TUAFCoWRef<ValueType, OtherAllocatorType>& Other)
	{
		return MakeImmutable(&Other.Get());
	}

	template<class ValueType, class AllocatorType>
	template<class OtherAllocatorType>
	inline TUAFCoWRef<ValueType, AllocatorType> TUAFCoWRef<ValueType, AllocatorType>::MakeCopy(const TUAFCoWRef<ValueType, OtherAllocatorType>& Other)
	{
		TUAFCoWRef<ValueType, AllocatorType> Result;

		uint8* CopyPtr = FAllocatorTypeTrait<AllocatorType>::Realloc(nullptr, 0, sizeof(ValueType));
		new(CopyPtr) ValueType(Other.Get());

		Result.ValuePtrAndFlags = reinterpret_cast<uintptr_t>(CopyPtr);
		checkf((Result.ValuePtrAndFlags & FLAGS_MASK) == 0, TEXT("Pointer must be aligned to 4 bytes to support CoW."));
		Result.ValuePtrAndFlags |= IS_MUTABLE_FLAG_BIT;
		Result.ValuePtrAndFlags |= OWNS_MEMORY_FLAG_BIT;

		return Result;
	}

	template<class ValueType, class AllocatorType>
	inline TUAFCoWRef<ValueType, AllocatorType>::TUAFCoWRef(const TUAFCoWRef<ValueType, AllocatorType>& Other)
		: ValuePtrAndFlags(reinterpret_cast<uintptr_t>(&Other.Get()))
	{
		checkf((ValuePtrAndFlags & FLAGS_MASK) == 0, TEXT("Pointer must be aligned to 4 bytes to support CoW."));
	}

	template<class ValueType, class AllocatorType>
	template<class OtherAllocatorType>
	inline TUAFCoWRef<ValueType, AllocatorType>::TUAFCoWRef(const TUAFCoWRef<ValueType, OtherAllocatorType>& Other)
		: ValuePtrAndFlags(reinterpret_cast<uintptr_t>(&Other.Get()))
	{
		checkf((ValuePtrAndFlags & FLAGS_MASK) == 0, TEXT("Pointer must be aligned to 4 bytes to support CoW."));
	}

	template<class ValueType, class AllocatorType>
	inline TUAFCoWRef<ValueType, AllocatorType>::TUAFCoWRef(TUAFCoWRef<ValueType, AllocatorType>&& Other)
		: ValuePtrAndFlags(Other.ValuePtrAndFlags)
	{
		Other.ValuePtrAndFlags = 0;
	}

	template<class ValueType, class AllocatorType>
	inline TUAFCoWRef<ValueType, AllocatorType>::~TUAFCoWRef()
	{
		ReleaseOwnedMemory();
	}

	template<class ValueType, class AllocatorType>
	inline TUAFCoWRef<ValueType, AllocatorType>& TUAFCoWRef<ValueType, AllocatorType>::operator=(const TUAFCoWRef<ValueType, AllocatorType>& Other)
	{
		const uintptr_t OtherValuePtr = reinterpret_cast<uintptr_t>(&Other.Get());

		// Guards against self assignment as well as assignment from a reference that aliases our own value
		if ((ValuePtrAndFlags & VALUE_PTR_MASK) != OtherValuePtr)
		{
			ReleaseOwnedMemory();

			ValuePtrAndFlags = OtherValuePtr;
			checkf((ValuePtrAndFlags & FLAGS_MASK) == 0, TEXT("Pointer must be aligned to 4 bytes to support CoW."));
		}

		return *this;
	}

	template<class ValueType, class AllocatorType>
	template<class OtherAllocatorType>
	inline TUAFCoWRef<ValueType, AllocatorType>& TUAFCoWRef<ValueType, AllocatorType>::operator=(const TUAFCoWRef<ValueType, OtherAllocatorType>& Other)
	{
		const uintptr_t OtherValuePtr = reinterpret_cast<uintptr_t>(&Other.Get());

		// Guards against assignment from a reference that aliases our own value
		if ((ValuePtrAndFlags & VALUE_PTR_MASK) != OtherValuePtr)
		{
			ReleaseOwnedMemory();

			ValuePtrAndFlags = OtherValuePtr;
			checkf((ValuePtrAndFlags & FLAGS_MASK) == 0, TEXT("Pointer must be aligned to 4 bytes to support CoW."));
		}

		return *this;
	}

	template<class ValueType, class AllocatorType>
	inline TUAFCoWRef<ValueType, AllocatorType>& TUAFCoWRef<ValueType, AllocatorType>::operator=(TUAFCoWRef<ValueType, AllocatorType>&& Other)
	{
		if (this != &Other)
		{
			ReleaseOwnedMemory();

			ValuePtrAndFlags = Other.ValuePtrAndFlags;
			Other.ValuePtrAndFlags = 0;
		}

		return *this;
	}

	template<class ValueType, class AllocatorType>
	inline TUAFCoWRef<ValueType, AllocatorType>& TUAFCoWRef<ValueType, AllocatorType>::operator=(ValueType&& Value)
	{
		// Value may be the value we own, so it must be moved out before that value is released.
		uint8* CopyPtr = FAllocatorTypeTrait<AllocatorType>::Realloc(nullptr, 0, sizeof(ValueType));
		new(CopyPtr) ValueType(MoveTemp(Value));

		ReleaseOwnedMemory();

		ValuePtrAndFlags = reinterpret_cast<uintptr_t>(CopyPtr);
		checkf((ValuePtrAndFlags & FLAGS_MASK) == 0, TEXT("Pointer must be aligned to 4 bytes to support CoW."));
		ValuePtrAndFlags |= IS_MUTABLE_FLAG_BIT;
		ValuePtrAndFlags |= OWNS_MEMORY_FLAG_BIT;

		return *this;
	}

	template<class ValueType, class AllocatorType>
	inline const ValueType& TUAFCoWRef<ValueType, AllocatorType>::Get() const
	{
		return *GetValuePtr();
	}

	template<class ValueType, class AllocatorType>
	inline ValueType& TUAFCoWRef<ValueType, AllocatorType>::GetMutable() &
	{
		if ((ValuePtrAndFlags & IS_MUTABLE_FLAG_BIT) == 0) [[unlikely]]
		{
			// We are immutable
			if ((ValuePtrAndFlags & OWNS_MEMORY_FLAG_BIT) != 0)
			{
				// We own the memory, mark it as mutable
				ValuePtrAndFlags |= IS_MUTABLE_FLAG_BIT;
			}
			else
			{
				// We do not own the memory, make a copy (Copy-on-Write)
				// Note that any existing const references remain valid since the original owner is keeping
				// the value we are copying from alive
				uint8* CopyPtr = FAllocatorTypeTrait<AllocatorType>::Realloc(nullptr, 0, sizeof(ValueType));
				new(CopyPtr) ValueType(*GetValuePtr());

				ValuePtrAndFlags = reinterpret_cast<uintptr_t>(CopyPtr);
				checkf((ValuePtrAndFlags & FLAGS_MASK) == 0, TEXT("Pointer must be aligned to 4 bytes to support CoW."));
				ValuePtrAndFlags |= IS_MUTABLE_FLAG_BIT;
				ValuePtrAndFlags |= OWNS_MEMORY_FLAG_BIT;
			}
		}

		return *GetValuePtr();
	}

	template<class ValueType, class AllocatorType>
	inline ValueType* TUAFCoWRef<ValueType, AllocatorType>::TryGetMutable() &
	{
		return IsMutable() ? GetValuePtr() : nullptr;
	}

	template<class ValueType, class AllocatorType>
	inline bool TUAFCoWRef<ValueType, AllocatorType>::IsMutable() const
	{
		return (ValuePtrAndFlags & IS_MUTABLE_FLAG_BIT) != 0;
	}

	template<class ValueType, class AllocatorType>
	inline bool TUAFCoWRef<ValueType, AllocatorType>::IsUnique() const
	{
		return (ValuePtrAndFlags & OWNS_MEMORY_FLAG_BIT) != 0;
	}

	template<class ValueType, class AllocatorType>
	inline ValueType* TUAFCoWRef<ValueType, AllocatorType>::GetValuePtr()
	{
		checkf(ValuePtrAndFlags != 0, TEXT("Attempting to access the value of an empty CoW Ref, it has most likely been moved from."));
		return reinterpret_cast<ValueType*>(ValuePtrAndFlags & VALUE_PTR_MASK);
	}

	template<class ValueType, class AllocatorType>
	inline const ValueType* TUAFCoWRef<ValueType, AllocatorType>::GetValuePtr() const
	{
		checkf(ValuePtrAndFlags != 0, TEXT("Attempting to access the value of an empty CoW Ref, it has most likely been moved from."));
		return reinterpret_cast<const ValueType*>(ValuePtrAndFlags & VALUE_PTR_MASK);
	}

	template<class ValueType, class AllocatorType>
	inline void TUAFCoWRef<ValueType, AllocatorType>::ReleaseOwnedMemory()
	{
		if ((ValuePtrAndFlags & OWNS_MEMORY_FLAG_BIT) != 0)
		{
			ValueType* ValuePtr = GetValuePtr();

			ValuePtr->~ValueType();
			FAllocatorTypeTrait<AllocatorType>::Realloc(reinterpret_cast<uint8*>(ValuePtr), sizeof(ValueType), 0);
		}
	}

	template<class ValueType, class AllocatorType>
	inline TUAFCoWRef<ValueType, AllocatorType>& FindMutableCoWRef(TUAFCoWRef<ValueType, AllocatorType>& Arg0, TUAFCoWRef<ValueType, AllocatorType>& Arg1)
	{
		if (Arg0.IsMutable())
		{
			return Arg0;
		}

		if (Arg1.IsMutable())
		{
			return Arg1;
		}

		// Neither is mutable, so writing will cost an upgrade whichever we pick. Prefer one that already owns
		// its memory, where that upgrade is a flag flip rather than a copy. Otherwise there is nothing to
		// choose between them and the write pays for a copy either way
		return Arg0.IsUnique() ? Arg0 : Arg1;
	}
}
