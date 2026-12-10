// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "UAF/AnimNodeCore/UAFAnimNodeTrace.h"

#include "UAFAnimOp.generated.h"

#define UE_API UAFANIMNODE_API

// Disable the debug pointer to our AnimOp owner in Test and Shipping builds
#define UAF_ENABLE_DEBUG_ANIMOP_OWNER (!UE_BUILD_SHIPPING && !UE_BUILD_TEST)

// Declares various implementation details for an animation operation
#define UAF_DECLARE_ANIMOP(AnimOpName) \
	virtual const UScriptStruct* GetStruct() const override { return AnimOpName::StaticStruct(); }

namespace UE::UAF
{
	class FUAFAnimNode;
	class FUAFAnimOpSyncEvaluator;
	class FUAFAnimOpNotifyEvaluator;
	class FUAFAnimOpValueEvaluator;
	struct FUAFSkipAnimOp;
}

namespace UE::UAF
{
	/**
	 * FUAFAnimOp
	 *
	 * An anim operation instance.
	 * AnimOps are used to produce and manipulate: animated values, notifies, and sync contributors.
	 */
	USTRUCT()
	struct FUAFAnimOp
	{
		GENERATED_BODY()

		// ForceInit constructor for TCppStructOps that creates an invalid AnimOp
		explicit FUAFAnimOp(EForceInit);
		UE_API virtual ~FUAFAnimOp();

		// Returns the derived type for the AnimOp
		virtual const UScriptStruct* GetStruct() const;

		// Reads or writes the state this AnimOp carries across frames through the archive
		// Ops are persistent by design, so what accumulates is sim state. A clone starts from a default
		// constructed op, so configuration the owning node set at construction has to travel here too.
		UE_API virtual void NetSerialize(FArchive& Ar);

		// Returns the number of inputs this AnimOp consumes
		[[nodiscard]] uint8 GetNumInputs() const;

		// Returns the number of outputs this AnimOp produces
		[[nodiscard]] uint8 GetNumOutputs() const;

		// Whether or not this op implements EvaluateValues(..)
		[[nodiscard]] bool HasEvaluateValues() const;

		// Whether or not this op implements EvaluateNotifies(..)
		[[nodiscard]] bool HasEvaluateNotifies() const;

		// Whether or not this op implements EvaluateSynchronization(..)
		[[nodiscard]] bool HasEvaluateSynchronization() const;

		// Whether or not this op outputs rotations that are not normalized (e.g. a partial weighted sum)
		// A later op is responsible for normalizing them, value validation skips the normalization check for this op
		// To opt in, declare in the derived type: static constexpr bool bProducesUnnormalizedRotations = true;
		// Types derived from an op that opted in inherit the declaration, declare it as false to opt out
		[[nodiscard]] bool ProducesUnnormalizedRotations() const;

		// Whether or not this op is a FUAFSkipAnimOp
		[[nodiscard]] bool IsSkipAnimOp() const;

		// Entry point for AnimOps that manipulate animated values
		// Values are evaluated first
		UE_API virtual void EvaluateValues(FUAFAnimOpValueEvaluator& Evaluator);

		// Entry point for AnimOps that manipulate notifies
		// Notifies are evaluated second
		UE_API virtual void EvaluateNotifies(FUAFAnimOpNotifyEvaluator& Evaluator);

		// Entry point for AnimOps that manipulate synchronization contributors
		// Synchronization is evaluated third
		UE_API virtual void EvaluateSynchronization(FUAFAnimOpSyncEvaluator& Evaluator);

		// Gets the debug owner for this AnimOp
		// Can be nullptr
		[[nodiscard]] const FUAFAnimNode* GetDebugOwner() const;

		// Sets the debug owner for this AnimOp
		void SetDebugOwner(const FUAFAnimNode* Owner);
		
		// Gets the Rewind Debugger trace instance id of this AnimOp (allocates one if not already allocated)
		UE_API uint64 GetDebugInstanceId() const;

	protected:
		// Initialization function should be called within the constructor of derived types
		template<class AnimOpType>
		void InitializeAs();

		UE_API FUAFAnimOp(uint8 NumInputs, uint8 NumOutputs);

	private:
#if UAF_ENABLE_DEBUG_ANIMOP_OWNER
		// The optional anim node that owns this AnimOp
		const FUAFAnimNode* DebugOwner = nullptr;
#endif
		
#if UAF_TRACE_ENABLED
		// Rewind Debugger Trace Id (mutable because it's allocated on first Get)
		mutable uint64 DebugInstanceId = 0;
#endif

		// How many inputs does this AnimOp consume
		// An input is anything an AnimOp pops from the evaluation stack or unconditionally mutates through PeekMutable (an input/output)
		UPROPERTY(VisibleAnywhere, Category = Properties)
		uint8 NumInputs = 0;

		// How many outputs does this AnimOp produce
		// An output is anything an AnimOp pushes onto the evaluation stack or unconditionally mutates through PeekMutable (an input/output)
		UPROPERTY(VisibleAnywhere, Category = Properties)
		uint8 NumOutputs = 0;

		// Whether or not this op implements EvaluateValues(..)
		bool bHasEvaluateValues : 1 = false;

		// Whether or not this op implements EvaluateNotifies(..)
		bool bHasEvaluateNotifies : 1 = false;

		// Whether or not this op implements EvaluateSynchronization(..)
		bool bHasEvaluateSynchronization : 1 = false;

		// Whether or not this op outputs rotations that are not normalized
		// Copied from AnimOpType::bProducesUnnormalizedRotations, a distinct name keeps the lookup in InitializeAs from finding this member
		bool bOutputsUnnormalizedRotations : 1 = false;

		// Whether or not this op is a FUAFSkipAnimOp, set by its constructor
		bool bIsSkipAnimOp : 1 = false;

#if DO_CHECK
		// Whether or not InitializeAs<T>(..) has been called
		bool bIsInitialized : 1 = false;
#endif

		friend FUAFSkipAnimOp;
	};

#if DO_CHECK
	// Takes an AnimOp as input and flattens it into an array
	// If it contains ArrayViews and Tuples, they are replace by their contents, recursively
	UE_API TArray<const FUAFAnimOp*> FlattenAnimOps(const FUAFAnimOp* RootAnimOp);
#endif

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline FUAFAnimOp::FUAFAnimOp(EForceInit)
		: NumInputs(0)
	{
#if DO_CHECK
		bIsInitialized = true;
#endif
	}

	inline const UScriptStruct* FUAFAnimOp::GetStruct() const
	{
		return FUAFAnimOp::StaticStruct();
	}

	inline uint8 FUAFAnimOp::GetNumInputs() const
	{
		return NumInputs;
	}

	inline uint8 FUAFAnimOp::GetNumOutputs() const
	{
		return NumOutputs;
	}

	inline bool FUAFAnimOp::HasEvaluateValues() const
	{
		return bHasEvaluateValues;
	}

	inline bool FUAFAnimOp::HasEvaluateNotifies() const
	{
		return bHasEvaluateNotifies;
	}

	inline bool FUAFAnimOp::HasEvaluateSynchronization() const
	{
		return bHasEvaluateSynchronization;
	}

	inline bool FUAFAnimOp::IsSkipAnimOp() const
	{
		return bIsSkipAnimOp;
	}

	template<class AnimOpType>
	inline void FUAFAnimOp::InitializeAs()
	{
		bHasEvaluateValues = !std::is_same_v<decltype(&AnimOpType::EvaluateValues), decltype(&FUAFAnimOp::EvaluateValues)>;
		bHasEvaluateNotifies = !std::is_same_v<decltype(&AnimOpType::EvaluateNotifies), decltype(&FUAFAnimOp::EvaluateNotifies)>;
		bHasEvaluateSynchronization = !std::is_same_v<decltype(&AnimOpType::EvaluateSynchronization), decltype(&FUAFAnimOp::EvaluateSynchronization)>;

		// Derived types opt in by declaring: static constexpr bool bProducesUnnormalizedRotations = true;
		if constexpr (requires { AnimOpType::bProducesUnnormalizedRotations; })
		{
			bOutputsUnnormalizedRotations = AnimOpType::bProducesUnnormalizedRotations;
		}

#if DO_CHECK
		bIsInitialized = true;
#endif
	}

	inline bool FUAFAnimOp::ProducesUnnormalizedRotations() const
	{
		return bOutputsUnnormalizedRotations;
	}

	inline const FUAFAnimNode* FUAFAnimOp::GetDebugOwner() const
	{
#if UAF_ENABLE_DEBUG_ANIMOP_OWNER
		return DebugOwner;
#else
		return nullptr;
#endif
	}

	inline void FUAFAnimOp::SetDebugOwner(const FUAFAnimNode* Owner)
	{
#if UAF_ENABLE_DEBUG_ANIMOP_OWNER
		DebugOwner = Owner;
#endif
	}
}

template<>
struct TStructOpsTypeTraits<UE::UAF::FUAFAnimOp> : TStructOpsTypeTraitsBase2<UE::UAF::FUAFAnimOp>
{
	enum
	{
		WithNoInitConstructor = true,
	};
};

#undef UE_API
