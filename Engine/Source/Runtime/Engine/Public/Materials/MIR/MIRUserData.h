// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "Materials/MIR/MIRCommon.h"
#include "Containers/Map.h"
#include "Misc/MemStack.h"
#include "Templates/UnrealTemplate.h"

#if WITH_EDITOR

#define UE_API ENGINE_API

namespace MIR {

// A typed container for arbitrary user data, backed by an external FMemStackBase.
//
// Registered entries are keyed by a (FName, TypeId) pair. The no-name overloads use FName{} as
// the implicit name, so by-type and by-name entries occupy disjoint slots. Get<T>() against a
// slot registered with a different type returns null, so a type mismatch reads as "not present"
// rather than silently miscasting.
//
// All values constructed through this container are owned by it: memory is taken from the
// allocator and the destructor (if non-trivial) runs when this FUserData is destroyed. APIs split
// along two axes, ownership-only vs. registered, and store-value vs. construct-in-place:
//
//   New<T>(Args...)              Construct, owned, NOT registered. Returns the new pointer.
//   Set<T>(Name, Value)          Register Value under (Name, T).
//   SetNew<T>(Name, Args...)     Construct in-place AND register under (Name, T). Returns the new pointer.
//   GetOrSet<T>(Name, Value)     Return the existing entry, or Set Value. Returns a reference.
//   GetOrSetNew<T>(Name, Args)   Return the existing entry, or SetNew. Returns a reference.
//
// The latest Set/SetNew wins for the matching Get. Earlier overrides remain owned and are still
// destroyed when this FUserData dies.
struct FUserData
{
	explicit FUserData(FMemStackBase& InAllocator);
	~FUserData();

	UE_NONCOPYABLE(FUserData);

	// Constructs T(Args...) in container-owned memory and returns the pointer. The instance is
	// owned (deferred-destructed at FUserData teardown) but NOT registered, so Get<T>() will not
	// locate it. Use this when you need an arena-allocated object whose lookup is handled elsewhere.
	template <typename T, typename... TArgs>
	T* New(TArgs&&... Args);

	// Registers Value under (Name, T). Latest call wins for that key.
	template <typename T>
	void Set(FName Name, T&& Value);

	// No-name overload: the slot is keyed by TDecay<T> alone, so the type itself acts as the key
	// and at most one value per distinct type can live in this unnamed slot.
	// Equivalent to Set<T>(FName{}, Forward<T>(Value)).
	template <typename T>
	void Set(T&& Value);

	// Constructs T(Args...) in container-owned memory and registers it under (Name, T). Returns
	// the new instance. Latest call wins for that key.
	template <typename T, typename... TArgs>
	T* SetNew(FName Name, TArgs&&... Args);

	// No-name overload: the slot is keyed by T alone, so the type itself acts as the key.
	// Equivalent to SetNew<T>(FName{}, Forward<TArgs>(Args)...).
	template <typename T, typename... TArgs>
	T* SetNew(TArgs&&... Args);

	// Returns a reference to the existing entry at (Name, T), or Sets Value and returns
	// the new entry. The reference is always valid for the lifetime of this FUserData.
	template <typename T>
	typename TDecay<T>::Type& GetOrSet(FName Name, T&& Value);

	// No-name overload: the slot is keyed by TDecay<T> alone, so the type itself acts as the key.
	// Equivalent to GetOrSet<T>(FName{}, Forward<T>(Value)).
	template <typename T>
	typename TDecay<T>::Type& GetOrSet(T&& Value);

	// Returns a reference to the existing entry at (Name, T), or calls SetNew<T>(Name, Args...)
	// and returns the new entry. The reference is always valid for the lifetime of this FUserData.
	template <typename T, typename... TArgs>
	T& GetOrSetNew(FName Name, TArgs&&... Args);

	// No-name overload: the slot is keyed by T alone, so the type itself acts as the key.
	// Equivalent to GetOrSetNew<T>(FName{}, Forward<TArgs>(Args)...).
	template <typename T, typename... TArgs>
	T& GetOrSetNew(TArgs&&... Args);

	// Returns a pointer to the entry registered under (Name, T), or null if absent or registered
	// with a different type.
	template <typename T>
	T* Get(FName Name = {});

	// Returns the stored value at (Name, T), or DefaultValue if absent or registered with a different type.
	// DefaultValue is taken by value so lvalues and rvalues both work; it is MoveTemp'd into the
	// return slot when no entry exists. For primitives and small types this lowers to plain copies.
	template <typename T>
	T GetOrDefault(FName Name, T DefaultValue);

	// Equivalent to GetOrDefault<T>(FName{}, DefaultValue).
	template <typename T>
	T GetOrDefault(T DefaultValue);

	/*--------------------------------- Internal ---------------------------------*/

	// Destroys all owned objects and clears all previously set user datas.
	// Note: this will NOT flush the allocator memory.
	void Empty();

	// Registers Destructor to be invoked on Data when this container is destroyed.
	UE_API void DeferDestruct(void* Data, void (*Destructor)(void*));

	// Backing allocator from which all owned values and bookkeeping nodes are taken.
	FMemStackBase& Allocator;

	// Map from (Name, TypeId) to the stored value pointer.
	TMap<TPair<FName, uintptr_t>, void*> Data;

	// Linked list of registered destructors, walked at destruction in reverse insertion order.
	struct FOwnedNode;
	FOwnedNode* OwnedHead = nullptr;
};


template <typename T, typename... TArgs>
T* FUserData::New(TArgs&&... Args)
{
	T* Ptr = new (Allocator.Alloc(sizeof(T), alignof(T))) T { Forward<TArgs>(Args)... };
	if constexpr (!std::is_trivially_destructible_v<T>)
	{
		DeferDestruct(Ptr, +[] (void* P) { static_cast<T*>(P)->~T(); });
	}
	return Ptr;
}

template <typename T, typename... TArgs>
T* FUserData::SetNew(FName Name, TArgs&&... Args)
{
	T* Ptr = New<T>(Forward<TArgs>(Args)...);
	Data.FindOrAdd(TPair<FName, uintptr_t>{ Name, MIR::GetTypeToken<T>() }) = Ptr;
	return Ptr;
}

template <typename T, typename... TArgs>
T* FUserData::SetNew(TArgs&&... Args)
{
	return SetNew<T>(FName{}, Forward<TArgs>(Args)...);
}

template <typename T>
void FUserData::Set(FName Name, T&& Value)
{
	SetNew<typename TDecay<T>::Type>(Name, Forward<T>(Value));
}

template <typename T>
void FUserData::Set(T&& Value)
{
	Set<T>(FName{}, Forward<T>(Value));
}

template <typename T>
typename TDecay<T>::Type& FUserData::GetOrSet(FName Name, T&& Value)
{
	using DecayedT = typename TDecay<T>::Type;
	if (DecayedT* Existing = Get<DecayedT>(Name))
	{
		return *Existing;
	}
	return *SetNew<DecayedT>(Name, Forward<T>(Value));
}

template <typename T>
typename TDecay<T>::Type& FUserData::GetOrSet(T&& Value)
{
	return GetOrSet<T>(FName{}, Forward<T>(Value));
}

template <typename T, typename... TArgs>
T& FUserData::GetOrSetNew(FName Name, TArgs&&... Args)
{
	if (T* Existing = Get<T>(Name))
	{
		return *Existing;
	}
	return *SetNew<T>(Name, Forward<TArgs>(Args)...);
}

template <typename T, typename... TArgs>
T& FUserData::GetOrSetNew(TArgs&&... Args)
{
	return GetOrSetNew<T>(FName{}, Forward<TArgs>(Args)...);
}

template <typename T>
T* FUserData::Get(FName Name)
{
	void* Found;
	if (MIR::Find(Data, TPair<FName, uintptr_t>{ Name, MIR::GetTypeToken<T>() }, Found))
	{
		return static_cast<T*>(Found);
	}
	return nullptr;
}

template <typename T>
T FUserData::GetOrDefault(FName Name, T DefaultValue)
{
	T* Ptr = Get<T>(Name);
	return Ptr ? *Ptr : MoveTemp(DefaultValue);
}

template <typename T>
T FUserData::GetOrDefault(T DefaultValue)
{
	return GetOrDefault<T>(FName{}, MoveTemp(DefaultValue));
}

} // namespace MIR

#undef UE_API

#endif // WITH_EDITOR
