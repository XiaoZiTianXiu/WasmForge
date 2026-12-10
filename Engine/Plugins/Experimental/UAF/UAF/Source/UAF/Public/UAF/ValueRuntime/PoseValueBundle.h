// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "UAF/ValueRuntime/ValueBundle.h"
#include "UAF/Attributes/UAFTranslationRetargetMode.h"

#define UE_API UAF_API

namespace UE::UAF
{
	/**
	 * FPoseValueBundle
	 *
	 * A non-owning typed overlay on FValueBundle that adds convenient accessors for common
	 * animation pose data (bone transforms, float curves, etc.).
	 *
	 * This class is not meant to be constructed directly. It adds no data members and
	 * FValueBundle has no v-table, so it can be safely reinterpret-cast from any FValueBundle
	 * regardless of allocator (stack or heap). Use the static From(), AsMutable(), TryAsMutable() or
	 * AsConst() helpers to obtain a FPoseValueBundle reference from an existing FValueBundle.
	 */
	class FPoseValueBundle : public FValueBundle
	{
	public:
		// A helper which forwards the arguments to FValueBundle
		FPoseValueBundle(const FNamedSetSchema& NamedSet, FReallocFun ReallocFun);

		using FValueBundle::operator=;

		constexpr static bool bHasIntrusiveUnsetOptionalState = true;
		using IntrusiveUnsetOptionalStateType = FPoseValueBundle;

		explicit FPoseValueBundle(FIntrusiveUnsetOptionalState Tag)
			: FValueBundle(Tag)
		{
		}

		[[nodiscard]] bool operator==(FIntrusiveUnsetOptionalState Tag) const
		{
			return FValueBundle::operator==(Tag);
		}

		// Struct for various pose init options.
		struct FInitParams
		{
			EBoneTransformType TransformType = DEFAULT_BONE_TRANSFORM_TYPE;

			// Support designated initializers while also compiling on unix via named constructor
			static FInitParams Default() { return FInitParams(); }
		};

		// Sets the space our values live in and default initializes this pose
		// For local/component space, we initialize with the reference pose
		// For additive space, we initialize with the additive identity
		// Other spaces initialize to their identity
		// For bone transforms, the specified format is used
		// Note that only bound values are default initialized, unbound values are left unchanged
		UE_API void InitPoseWithValueSpace(FValueSpace ValueSpace, FInitParams InitParams = FInitParams::Default());

		// -------------------------------------------------------------------
		//  Typed accessors for common pose data
		// -------------------------------------------------------------------

		/**
		 * Returns the bone transform map, or nullptr if this bundle doesn't contain bone transforms.
		 *
		 * Example: Read/write a single bone by index
		 * @code
		 *   TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = Pose.FindBoneTransforms();
		 *
		 *   // Read
		 *   FTransform CurrentTransform = (*BoneTransforms)[Mapping.BoneIndex].Value;
		 *
		 *   // Write
		 *   (*BoneTransforms)[Mapping.BoneIndex].Value = NewTransform;
		 * @endcode
		 *
		 * Example: Look up a bone by name
		 * @code
		 *   TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = Pose.FindBoneTransforms();
		 *   const FTypedSetSchema& BoneTypedSet = BoneTransforms->GetTypedSet();
		 *   FAttributeSetIndex HeadIndex = BoneTypedSet.FindIndex(FName("head"));
		 *   if (HeadIndex.IsValid())
		 *   {
		 *       FTransform HeadTransform = (*BoneTransforms)[HeadIndex].Value;
		 *   }
		 * @endcode
		 *
		 * Example: Iterate through all bones:
		 * @code
		 *   TBoundValueMap<FBoneTransformAnimationAttribute>* BoneTransforms = Pose.FindBoneTransforms();
		 *   const int32 NumBones = BoneTransforms->Num();
		 *   FBoneTransformAnimationAttribute* BoneData = BoneTransforms->GetData();
		 *   for (int32 BoneIndex = 0; BoneIndex < NumBones; ++BoneIndex)
		 *   {
		 *       FTransform& BoneTransform = BoneData[BoneIndex].Value;
		 *       // Read or modify BoneTransform
		 *   }
		 * @endcode
		 */
		[[nodiscard]] TBoundValueMap<FBoneTransformAnimationAttribute>* FindBoneTransforms();
		[[nodiscard]] const TBoundValueMap<FBoneTransformAnimationAttribute>* FindBoneTransforms() const;

		/**
		 * Returns the float curve map (morph targets, control curves, material params), or nullptr if not present.
		 * To look up curves by name, use GetTypedSet() on the returned map for the name-to-index mapping.
		 *
		 * Example: Read/write a curve by name
		 * @code
		 *   TBoundValueMap<FFloatAnimationAttribute>* FloatCurves = Pose.FindFloatCurves();
		 *   const FTypedSetSchema& FloatTypedSet = FloatCurves->GetTypedSet();
		 *   FAttributeSetIndex Index = FloatTypedSet.FindIndex(FName("smile_left"));
		 *   if (Index.IsValid())
		 *   {
		 *       float Value = (*FloatCurves)[Index].Value;        // Read
		 *       (*FloatCurves)[Index].Value = 0.75f;              // Write
		 *   }
		 * @endcode
		 *
		 * Example: Iterate all curves and scale them:
		 * @code
		 *   TBoundValueMap<FFloatAnimationAttribute>* FloatCurves = Pose.FindFloatCurves();
		 *   const int32 NumCurves = FloatCurves->Num();
		 *   FFloatAnimationAttribute* CurveData = FloatCurves->GetData();
		 *   for (int32 CurveIndex = 0; CurveIndex < NumCurves; ++CurveIndex)
		 *   {
		 *       CurveData[CurveIndex].Value *= 0.5f;
		 *   }
		 * @endcode
		 */
		[[nodiscard]] TBoundValueMap<FFloatAnimationAttribute>* FindFloatCurves();
		[[nodiscard]] const TBoundValueMap<FFloatAnimationAttribute>* FindFloatCurves() const;

		/**
		 * Returns whether this bundle contains bone transforms.
		 * @note Performs a map lookup internally (O(log N) where N is the number of bound value maps, typically very small).
		 *		 Cache the result rather than calling per-iteration in tight loops.
		 */
		[[nodiscard]] bool HasBoneTransforms() const;

		/**
		 * Returns whether this bundle contains float curves.
		 * @note Performs a map lookup internally (O(log N) where N is the number of bound value maps, typically very small).
		 *		 Cache the result rather than calling per-iteration in tight loops.
		 */
		[[nodiscard]] bool HasFloatCurves() const;

		/**
		 * Returns the per-bone translation retarget modes (baked into the named set's defaults), indexed by the
		 * bone typed set's FAttributeSetIndex.
		 * Fetch this once and index it, rather than querying per bone.
		 */
		[[nodiscard]] TConstArrayView<EUAFTranslationRetargetMode> GetRetargetModes() const;

		// -------------------------------------------------------------------
		//  Cast helpers
		// -------------------------------------------------------------------

		/**
		 * Reinterpret a FValueBundle reference as a FPoseValueBundle.
		 * Safe because FPoseValueBundle adds no data members and FValueBundle has no vtable.
		 */
		[[nodiscard]] static FPoseValueBundle& From(FValueBundle& Bundle);

		/** @copydoc From(FValueBundle&) */
		[[nodiscard]] static const FPoseValueBundle& From(const FValueBundle& Bundle);

		/**
		 * Cast a CoW reference to a mutable FPoseValueBundle. Upgrades the reference internally so the
		 * caller doesn't have to, which performs a Copy-on-Write if it was immutable and non-owning.
		 * Never returns null; an empty bundle is still a valid bundle.
		 *
		 * Prefer validating through AsConst() and calling this at the point of first write, so that a
		 * code path which bails out early does not pay for a copy it never uses. Use TryAsMutable()
		 * when the copy cost is not acceptable at all.
		 *
		 * Typical usage:
		 * @code
		 *   FValueBundleCoWRef InputRef = Evaluator.GetEvaluationStack().Pop();
		 *   FPoseValueBundle& Pose = FPoseValueBundle::AsMutable(InputRef);
		 * @endcode
		 */
		template<typename CoWRefType>
		[[nodiscard]] static FPoseValueBundle& AsMutable(CoWRefType& Ref);

		/**
		 * Cast a CoW reference to a mutable FPoseValueBundle only if it is already mutable, returning
		 * nullptr otherwise. Never copies and never upgrades the reference.
		 */
		template<typename CoWRefType>
		[[nodiscard]] static FPoseValueBundle* TryAsMutable(CoWRefType& Ref);

		/**
		 * Cast a CoW reference to a const FPoseValueBundle. Never returns null.
		 */
		template<typename CoWRefType>
		[[nodiscard]] static const FPoseValueBundle& AsConst(const CoWRefType& Ref);

		/**
		 * Disallowed for rvalue references: the returned bundle lives in the reference, so a temporary would
		 * take it back down with it at the end of the full expression.
		 * AsMutable() and TryAsMutable() bind lvalues only and so cannot be reached this way.
		 */
		template<typename CoWRefType>
		static const FPoseValueBundle& AsConst(const CoWRefType&& Ref) = delete;
	};

	static_assert(sizeof(FPoseValueBundle) == sizeof(FValueBundle), "Types must have the same size to allow casting usage in From(..)");

	// A heap allocated pose value bundle
	class FPoseValueBundleHeap : public FPoseValueBundle
	{
	public:
		FPoseValueBundleHeap() = delete;

		// Constructs an empty pose bundle based on the specified named set
		explicit FPoseValueBundleHeap(const FNamedSetSchema& NamedSet);

		using FPoseValueBundle::operator=;

		constexpr static bool bHasIntrusiveUnsetOptionalState = true;
		using IntrusiveUnsetOptionalStateType = FPoseValueBundleHeap;

		explicit FPoseValueBundleHeap(FIntrusiveUnsetOptionalState Tag)
			: FPoseValueBundle(Tag)
		{
		}

		[[nodiscard]] bool operator==(FIntrusiveUnsetOptionalState Tag) const
		{
			return FPoseValueBundle::operator==(Tag);
		}
	};

	// A Mem-Stack allocated pose value bundle
	class FPoseValueBundleStack : public FPoseValueBundle
	{
	public:
		FPoseValueBundleStack() = delete;

		// Constructs an empty pose bundle based on the specified named set
		explicit FPoseValueBundleStack(const FNamedSetSchema& NamedSet);

		using FPoseValueBundle::operator=;

		constexpr static bool bHasIntrusiveUnsetOptionalState = true;
		using IntrusiveUnsetOptionalStateType = FPoseValueBundleStack;

		explicit FPoseValueBundleStack(FIntrusiveUnsetOptionalState Tag)
			: FPoseValueBundle(Tag)
		{
		}

		[[nodiscard]] bool operator==(FIntrusiveUnsetOptionalState Tag) const
		{
			return FPoseValueBundle::operator==(Tag);
		}
	};

	using FPoseValueBundlePtr = TSharedPtr<FPoseValueBundle, ESPMode::ThreadSafe>;

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline FPoseValueBundle::FPoseValueBundle(const FNamedSetSchema& InNamedSet, FReallocFun InReallocFun)
		: FValueBundle(InNamedSet, InReallocFun)
	{
	}

	inline TBoundValueMap<FBoneTransformAnimationAttribute>* FPoseValueBundle::FindBoneTransforms()
	{
		return GetBoundValueMaps().Find<FBoneTransformAnimationAttribute>(
			FAttributeMappingKey::MakeFromTo<FBoneTransformAnimationAttribute>());
	}

	inline const TBoundValueMap<FBoneTransformAnimationAttribute>* FPoseValueBundle::FindBoneTransforms() const
	{
		return GetBoundValueMaps().Find<FBoneTransformAnimationAttribute>(
			FAttributeMappingKey::MakeFromTo<FBoneTransformAnimationAttribute>());
	}

	inline TBoundValueMap<FFloatAnimationAttribute>* FPoseValueBundle::FindFloatCurves()
	{
		return GetBoundValueMaps().Find<FFloatAnimationAttribute>(
			FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute>());
	}

	inline const TBoundValueMap<FFloatAnimationAttribute>* FPoseValueBundle::FindFloatCurves() const
	{
		return GetBoundValueMaps().Find<FFloatAnimationAttribute>(
			FAttributeMappingKey::MakeFromTo<FFloatAnimationAttribute>());
	}

	inline bool FPoseValueBundle::HasBoneTransforms() const
	{
		return FindBoneTransforms() != nullptr;
	}

	inline bool FPoseValueBundle::HasFloatCurves() const
	{
		return FindFloatCurves() != nullptr;
	}

	inline TConstArrayView<EUAFTranslationRetargetMode> FPoseValueBundle::GetRetargetModes() const
	{
		return GetNamedSet().GetDefaultRetargetModes();
	}

	inline FPoseValueBundle& FPoseValueBundle::From(FValueBundle& Bundle)
	{
		return static_cast<FPoseValueBundle&>(Bundle);
	}

	inline const FPoseValueBundle& FPoseValueBundle::From(const FValueBundle& Bundle)
	{
		return static_cast<const FPoseValueBundle&>(Bundle);
	}

	template<typename CoWRefType>
	inline FPoseValueBundle& FPoseValueBundle::AsMutable(CoWRefType& Ref)
	{
		return From(Ref.GetMutable());
	}

	template<typename CoWRefType>
	inline FPoseValueBundle* FPoseValueBundle::TryAsMutable(CoWRefType& Ref)
	{
		FValueBundle* Bundle = Ref.TryGetMutable();
		return Bundle != nullptr ? &From(*Bundle) : nullptr;
	}

	template<typename CoWRefType>
	inline const FPoseValueBundle& FPoseValueBundle::AsConst(const CoWRefType& Ref)
	{
		return From(Ref.Get());
	}

	inline FPoseValueBundleHeap::FPoseValueBundleHeap(const FNamedSetSchema& NamedSet)
		: FPoseValueBundle(NamedSet, &FAllocatorTypeTrait<FDefaultAllocator>::Realloc)
	{
	}

	inline FPoseValueBundleStack::FPoseValueBundleStack(const FNamedSetSchema& NamedSet)
		: FPoseValueBundle(NamedSet, &FAllocatorTypeTrait<TMemStackAllocator<>>::Realloc)
	{
	}

	static_assert(sizeof(TOptional<FPoseValueBundle>) == sizeof(FPoseValueBundle));
	static_assert(sizeof(TOptional<FPoseValueBundleHeap>) == sizeof(FPoseValueBundleHeap));
	static_assert(sizeof(TOptional<FPoseValueBundleStack>) == sizeof(FPoseValueBundleStack));
} // namespace UE::UAF

#undef UE_API
