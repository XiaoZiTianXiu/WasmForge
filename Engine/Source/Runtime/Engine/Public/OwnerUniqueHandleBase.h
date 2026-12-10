// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AutoRTFM.h"
#include "Misc/UEOps.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/ObjectMacros.h"
#include "UObject/WeakObjectPtr.h"

#include "Subsystems/Subsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

#include "OwnerUniqueHandleBase.generated.h"

/**
 * Base USTRUCT for owner-scoped handles, which are opaque handles whose values are only valid for
 * use with their owning UObject. The Handle contains a WeakObjectPtr to its Owner.
 *
 * Consider UAbilitySystemComponent generates FActiveGameplayEffectHandles.
 * ASC1 can generate Handle1 and ASC2 can generate Handle2.
 * It is invalid for ASC1 to use Handle2 or for ASC2 to use Handle1.
 * 
 * Prefer this Handle type over FGloballyUniqueHandleBase whenever the Handle usage is tied to a
 * particular UObject instance. This Handle is smaller & requires less bandwidth to replicate.
 *
 * Derived handles MUST invoke UE_DECLARE_OWNER_UNIQUE_HANDLE(HandleType, OwnerType) in their body.
 *
 * GetTypeHash is inherited from this base; derived handles may override it if they ever need to
 * include additional identity state beyond (HandleValue, Owner).
 */
USTRUCT()
struct FOwnerUniqueHandleBase
{
	GENERATED_BODY()

	/** Reset transient variables that are skipped in BP */
	UE_REWRITE void PostScriptConstruct()
	{
		HandleValue = 0;
		Owner.Reset();
	}

	/** Was a valid Handle ever assigned? Does not take into account Owner lifetime. */
	UE_REWRITE bool IsValid() const { return HandleValue != 0; }

	/** Return an identifier for this Handle */
	[[nodiscard]] UE_REWRITE FString ToString() const
	{
		return IsValid()
			? FString::Printf(TEXT("%s-%u"), *Owner.GetName(), HandleValue)
			: FString(TEXT("Invalid"));
	}

	/*
	 * GetTypeHash lives on the base so derived handles pick it up via ADL. A derived
	 * handle can still override by declaring a hidden friend GetTypeHash(const FDerived&)
	 * — a better overload match than the base's. Cross-type hashing compiles and returns
	 * the same bits for the same (Handle, Owner) pair, which is harmless: equality is
	 * type-strict (see the macro), so TMap<FDerivedA> never collides with FDerivedB.
	 *
	 * UEOpEquals intentionally lives in the macro, not here. A base-class version would
	 * make FDerivedA == FDerivedB compile as a cross-type comparison, which is a trap —
	 * different handle types carry different semantics even when their (Handle, Owner)
	 * pairs coincide. Per-derived UEOpEquals rejects that at compile time.
	 */
	[[nodiscard]] UE_REWRITE friend uint32 GetTypeHash(const FOwnerUniqueHandleBase& H)
	{
		return HashCombine(::GetTypeHash(H.HandleValue), GetTypeHash(H.Owner));
	}

protected:
	/**
	 * A generated value that should be unique to the Owner. Legacy assets saved with a
	 * "Handle" UPROPERTY of a different type can absorb the legacy tag silently via deprecation.
	 */
	UPROPERTY(Transient)
	uint32 HandleValue = 0;

	/**
	 * The Owner of the Handle. The handle is only considered valid when used by this Owner.
	 */
	UPROPERTY(Transient)
	TWeakObjectPtr<UObject> Owner;

	/**
	 * Initialize the Handle with the Owner and a pointer-to-member to the counter
	 * field that lives on Owner's class. The pointer-to-member parameter is what
	 * gives us the type guarantee: the compiler rejects any counter that is not
	 * declared as a uint32 member of TOwner; that way the caller cannot pair an
	 * Owner with a counter from a different instance.
	 *
	 * Typical use:
	 *   Out.Init(OwningASC, &UAbilitySystemComponent::NextActiveGameplayEffectHandleCounter);
	 *
	 * @param InOwner       The Owner of the Handle. Must derive from UObject.
	 * @param CounterMember Pointer-to-member identifying the counter field on TOwner.
	 *                      Mutated to generate a unique value.
	 */
	template <typename TOwner>
	void Init(TOwner* InOwner, uint32 TOwner::* CounterMember)
	{
		static_assert(TIsDerivedFrom<TOwner, UObject>::Value, "TOwner must derive from UObject");
		check(InOwner);
		Owner = InOwner;

		uint32& OwnerCounter = InOwner->*CounterMember;
		uint32 Next = ++OwnerCounter;
		if (!ensureMsgf(Next != 0,
			TEXT("FOwnerUniqueHandleBase counter wrapped - handle identity may collide with an earlier handle from the same owner")))
		{
			// Skip past 0, which is reserved for invalid. The next handle will still likely be unique
			// (the Owner should have retired these old handles).
			Next = ++OwnerCounter;
		}
		HandleValue = Next;
	}
};

/**
 * Enables PostScriptConstruct for a derived handle. Struct ops traits are specialized on the exact
 * type and are NOT inherited, so each derived handle must declare its own or PostScriptConstruct
 * never runs. Invoke at FILE scope (outside the struct body), unlike UE_DECLARE_OWNER_UNIQUE_HANDLE.
 */
#define UE_DECLARE_OWNER_UNIQUE_HANDLE_TRAITS(HandleType)                                         \
	template<>                                                                                    \
	struct TStructOpsTypeTraits<HandleType> : public TStructOpsTypeTraitsBase2<HandleType>        \
	{                                                                                             \
		enum { WithPostScriptConstruct = true };                                                  \
	}

/**
 * Emits UEOpEquals (strict same-type, so FDerivedA == FDerivedB is a compile error), Invalidate, and
 * typed GetOwner/SetOwner for a handle derived from FOwnerUniqueHandleBase. GetOwner also carries
 * compile-time checks banning non-migrating owner types (USubsystem, UGameInstance, UEngine, UWorld)
 * with an error message pointing authors to FGloballyUniqueHandleBase for subsystem-scoped handles.
 *
 * The macro does NOT emit a GenerateNewHandle factory. Every derived handle supplies its own factory
 * that takes the owner, reads the owner's counter, and writes Handle (via Init) and Owner.
 */
#define UE_DECLARE_OWNER_UNIQUE_HANDLE(HandleType, OwnerType)                                    \
	static_assert(TIsDerivedFrom<HandleType, FOwnerUniqueHandleBase>::Value,                     \
		#HandleType " must derive from FOwnerUniqueHandleBase");                                 \
	bool UEOpEquals(const HandleType& Other) const                                               \
		{ return HandleValue == Other.HandleValue && Owner == Other.Owner; }                     \
	void Invalidate() { *this = HandleType{}; }                                                  \
	/*                                                                                           \
	 * GetOwner is a function template to delay the static_asserts.                              \
	 * Callers use this as a plain method: Handle.GetOwner().                                    \
	 */                                                                                          \
	template <typename TDefaulted = OwnerType>                                                   \
	TDefaulted* GetOwner() const                                                                 \
	{                                                                                            \
		static_assert(std::is_same_v<TDefaulted, OwnerType>,                                     \
			"Do not explicitly specify the template argument to GetOwner");                      \
		static_assert(TIsDerivedFrom<TDefaulted, UObject>::Value,                                \
			#OwnerType " must derive from UObject");                                             \
		static_assert(!TIsDerivedFrom<TDefaulted, USubsystem>::Value,                            \
			#OwnerType " derives from USubsystem. Subsystems don't migrate between servers. "    \
			"Use FGloballyUniqueHandleBase instead for subsystem-scoped handles.");              \
		static_assert(!TIsDerivedFrom<TDefaulted, UGameInstance>::Value,                         \
			#OwnerType " derives from UGameInstance. GameInstances don't migrate. "              \
			"Use FGloballyUniqueHandleBase.");                                                   \
		static_assert(!TIsDerivedFrom<TDefaulted, UEngine>::Value,                               \
			#OwnerType " derives from UEngine. UEngine is process-global. "                      \
			"Use FGloballyUniqueHandleBase.");                                                   \
		static_assert(!TIsDerivedFrom<TDefaulted, UWorld>::Value,                                \
			#OwnerType " derives from UWorld. Worlds are per-process. "                          \
			"Use FGloballyUniqueHandleBase.");                                                   \
		ensureMsgf(!IsValid() || Owner.IsValid(),                                                \
			TEXT("%s has valid counter but null Owner. Did a PostReplicated* path forget "       \
				 "to call SetOwner on this handle?"), TEXT(#HandleType));                        \
		return Cast<TDefaulted>(Owner.Get());                                                    \
	}                                                                                            \
	/*                                                                                           \
	 * SetOwner is also a function template for the same reason as GetOwner.                     \
	 */                                                                                          \
	template <typename TDefaulted = OwnerType>                                                   \
	void SetOwner(TDefaulted* InOwner)                                                           \
	{                                                                                            \
		static_assert(std::is_same_v<TDefaulted, OwnerType>,                                     \
			"Do not explicitly specify the template argument to SetOwner");                      \
		Owner = InOwner;                                                                         \
	}
