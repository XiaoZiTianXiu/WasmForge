// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/IntrusiveUnsetOptionalState.h"
#include "Misc/MemStack.h"
#include "UAF/Attributes/NamedSetSchema.h"
#include "UAF/ValueRuntime/BoundMapCollection.h"
#include "UAF/ValueRuntime/IndirectAllocator.h"
#include "UAF/ValueRuntime/UnboundMapCollection.h"
#include "UAF/ValueRuntime/ValueSpace.h"

#include "ValueBundle.generated.h"

#define UE_API UAF_API

namespace UE::UAF
{
	struct FInputValueTrait;
	class IVirtualValueBundle;
};

struct FUAFWeakSystemReference;

namespace UE::UAF
{
	/*
	 * Value Bundle
	 *
	 * This struct holds values produced by UAF. They come in two flavors: bound and unbound.
	 * Bound values are fast and defined up front in the skeleton set binding asset.
	 * Unbound values are slower but produced on demand during evaluation.
	 *
	 * A bundle always refers to a named set. A bundle holding no values is still bound to its
	 * set and reports IsEmpty(), so callers that need to represent "no bundle at all" should
	 * hold a TOptional<FValueBundle> which costs no extra space.
	 */
	class FValueBundle
	{
	public:
		FValueBundle() = delete;
		UE_API FValueBundle(const FNamedSetSchema& NamedSet, FReallocFun InReallocFun);
		UE_API FValueBundle(const FValueBundle& Other);
		UE_API FValueBundle(FValueBundle&& Other);
		~FValueBundle();

		UE_API FValueBundle& operator=(const FValueBundle& Other);
		UE_API FValueBundle& operator=(FValueBundle&& Other);

		// Returns whether or not we are empty, if searching for empty poses use !FPoseValueBundle::HasBoneTransforms() instead.
		[[nodiscard]] bool IsEmpty() const;

		// Returns the named set this collection maps to
		[[nodiscard]] const FNamedSetSchema& GetNamedSet() const;

		// Returns the space our values live in
		[[nodiscard]] FValueSpace GetValueSpace() const;

		// Sets the space our values live in
		// Note that care must be taken when changing the value space as all values within the collection must be migrated accordingly
		void SetValueSpace(FValueSpace ValueSpace);

		// Returns whether or not the space our values live in is additive
		[[nodiscard]] bool IsAdditive() const;

		// Drops every bound value we hold and rebases the bundle onto the specified named set
		void ResetBoundMaps(const FNamedSetSchema& NamedSet);

		// Same as ResetBoundMaps, but also resets unbound (Ex: curves).
		void Reset(const FNamedSetSchema& NamedSet);

		// Drops every value we hold, retaining our named set
		void Empty();

		// Returns the allocator function this collection was initialized with
		[[nodiscard]] FReallocFun GetAllocator() const;

		// Returns a collection of bound value maps
		[[nodiscard]] FBoundMapCollection& GetBoundValueMaps();
		[[nodiscard]] const FBoundMapCollection& GetBoundValueMaps() const;

		// Returns a collection of unbound value maps
		[[nodiscard]] FUnboundMapCollection& GetUnboundValueMaps();
		[[nodiscard]] const FUnboundMapCollection& GetUnboundValueMaps() const;

		constexpr static bool bHasIntrusiveUnsetOptionalState = true;
		using IntrusiveUnsetOptionalStateType = FValueBundle;

		// A bundle is never legally without a named set, so we borrow that as the unset state
		UE_API explicit FValueBundle(FIntrusiveUnsetOptionalState Tag);
		[[nodiscard]] bool operator==(FIntrusiveUnsetOptionalState) const { return NamedSet == nullptr; }

	private:
		// The named set we are based on, every set mapping uses a typed set within it.
		// Never null, a bundle is always constructed against a named set.
		// The one exception is TOptional's unset state, which no caller can observe as a live bundle.
		// A non-owning interior pointer into the schema that baked it, so the caller is
		// responsible for keeping that schema alive for as long as the bundle lives.
		const FNamedSetSchema* NamedSet = nullptr;

		// A collection of bound value maps
		FBoundMapCollection BoundMaps;

		// A collection of unbound value maps
		FUnboundMapCollection UnboundMaps;

		// The space in which our values live
		FValueSpace ValueSpace;

		// The indirect allocator function pointer
		FReallocFun ReallocFun = nullptr;
	};

	// A heap allocated value bundle
	class FValueBundleHeap : public FValueBundle
	{
	public:
		FValueBundleHeap() = delete;

		// Constructs an empty bundle based on the specified named set
		explicit FValueBundleHeap(const FNamedSetSchema& NamedSet);

		using FValueBundle::operator=;

		constexpr static bool bHasIntrusiveUnsetOptionalState = true;
		using IntrusiveUnsetOptionalStateType = FValueBundleHeap;

		explicit FValueBundleHeap(FIntrusiveUnsetOptionalState Tag)
			: FValueBundle(Tag)
		{
		}

		[[nodiscard]] bool operator==(FIntrusiveUnsetOptionalState Tag) const
		{
			return FValueBundle::operator==(Tag);
		}
	};

	// A Mem-Stack allocated value bundle
	class FValueBundleStack : public FValueBundle
	{
	public:
		FValueBundleStack() = delete;

		// Constructs an empty bundle based on the specified named set
		explicit FValueBundleStack(const FNamedSetSchema& NamedSet);

		using FValueBundle::operator=;

		constexpr static bool bHasIntrusiveUnsetOptionalState = true;
		using IntrusiveUnsetOptionalStateType = FValueBundleStack;

		explicit FValueBundleStack(FIntrusiveUnsetOptionalState Tag)
			: FValueBundle(Tag)
		{
		}

		[[nodiscard]] bool operator==(FIntrusiveUnsetOptionalState Tag) const
		{
			return FValueBundle::operator==(Tag);
		}
	};

	using FValueBundlePtr = TSharedPtr<FValueBundle, ESPMode::ThreadSafe>;
}

/*
 * Value Bundle
 *
 * 
 * This struct holds attributes produced by UAF. They come in two flavors: static (set map) and dynamic (map).
 * Static attributes are fast and defined up front in the skeleton set binding asset.
 * Dynamic attributes are slower but produced on demand during evaluation.
 * This struct can also represent a 'virtual value', for instance an inlined, or owned graph instance 
 */
USTRUCT(BlueprintType, meta = (DisplayName = "Value Bundle"))
struct FUAFValueBundle
{
	GENERATED_BODY()

	FUAFValueBundle() = default;

	// Set as a reference pose (the assumed value of an empty value bundle)
	void SetAsRefPose()
	{
		Impl.Reset();
	}

	// Get whether this is a reference pose
	bool IsRefPose() const
	{
		return !Impl.IsValid();
	}

	// Set as a virtual bundle that reads another system's output pose (used to chain modifier-stack layers).
	// Cross-module-safe wrapper around SetAs<FVirtualValueBundle_SystemOutput>, whose type is module-private.
	UE_API void SetAsSystemOutput(const FUAFWeakSystemReference& InSystemReference);

	// Set as an implementation - @see UE::UAF::IVirtualValueBundle
	template<typename ImplType, typename... ArgsType>
	void SetAs(ArgsType&&... InArgs)
	{
		static_assert(std::is_base_of_v<UE::UAF::IVirtualValueBundle, ImplType>, "Value Bundle Implementation must be a child of UE::UAF::IVirtualValueBundle");
		Impl = MakeShared<ImplType>(Forward<ArgsType>(InArgs)...);
	}

	// Access the implementation
	const UE::UAF::IVirtualValueBundle* GetImpl() const
	{
		return Impl.Get();
	}

	// Access the implementation, asserting if it is invalid/refpose
	UE::UAF::IVirtualValueBundle& GetImplChecked() const
	{
		check(Impl.IsValid());
		return *Impl.Get();
	}

	constexpr static bool bHasIntrusiveUnsetOptionalState = true;
	using IntrusiveUnsetOptionalStateType = FUAFValueBundle;

	explicit FUAFValueBundle(FIntrusiveUnsetOptionalState Tag)
		: Impl(Tag)
	{
	}

	[[nodiscard]] bool operator==(FIntrusiveUnsetOptionalState Tag) const
	{
		return Impl == Tag;
	}

private:
	// Implementation
	TSharedPtr<UE::UAF::IVirtualValueBundle> Impl;
};

//////////////////////////////////////////////////////////////////////////
// Inline implementation

namespace UE::UAF
{
	// Both map collections free their own memory, we have nothing to do here
	inline FValueBundle::~FValueBundle() = default;

	inline bool FValueBundle::IsEmpty() const
	{
		return BoundMaps.IsEmpty() && UnboundMaps.IsEmpty();
	}

	inline const FNamedSetSchema& FValueBundle::GetNamedSet() const
	{
		return *NamedSet;
	}

	inline FValueSpace FValueBundle::GetValueSpace() const
	{
		return ValueSpace;
	}

	inline void FValueBundle::SetValueSpace(FValueSpace InValueSpace)
	{
		ValueSpace = InValueSpace;
	}

	inline bool FValueBundle::IsAdditive() const
	{
		return ValueSpace.IsAdditive();
	}

	inline void FValueBundle::ResetBoundMaps(const FNamedSetSchema& InNamedSet)
	{
		BoundMaps.Reset(InNamedSet);
		NamedSet = &InNamedSet;
		ValueSpace = FValueSpace();
	}

	inline void FValueBundle::Reset(const FNamedSetSchema& InNamedSet)
	{
		ResetBoundMaps(InNamedSet);
		UnboundMaps.Reset();
	}

	inline void FValueBundle::Empty()
	{
		BoundMaps.Empty();
		UnboundMaps.Empty();

		ValueSpace = FValueSpace();
	}

	inline FReallocFun FValueBundle::GetAllocator() const
	{
		return ReallocFun;
	}

	inline FBoundMapCollection& FValueBundle::GetBoundValueMaps()
	{
		return BoundMaps;
	}

	inline const FBoundMapCollection& FValueBundle::GetBoundValueMaps() const
	{
		return BoundMaps;
	}

	inline FUnboundMapCollection& FValueBundle::GetUnboundValueMaps()
	{
		return UnboundMaps;
	}

	inline const FUnboundMapCollection& FValueBundle::GetUnboundValueMaps() const
	{
		return UnboundMaps;
	}

	inline FValueBundleHeap::FValueBundleHeap(const FNamedSetSchema& NamedSet)
		: FValueBundle(NamedSet, &FAllocatorTypeTrait<FDefaultAllocator>::Realloc)
	{
	}

	inline FValueBundleStack::FValueBundleStack(const FNamedSetSchema& NamedSet)
		: FValueBundle(NamedSet, &FAllocatorTypeTrait<TMemStackAllocator<>>::Realloc)
	{
	}

	static_assert(sizeof(TOptional<FValueBundle>) == sizeof(FValueBundle));
	static_assert(sizeof(TOptional<FValueBundleHeap>) == sizeof(FValueBundleHeap));
	static_assert(sizeof(TOptional<FValueBundleStack>) == sizeof(FValueBundleStack));
	static_assert(sizeof(TOptional<FUAFValueBundle>) == sizeof(FUAFValueBundle));
}

#undef UE_API
