// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Misc/Optional.h"
#include "Templates/NonNullPointer.h"
#include "UAF/AnimOpCore/UAFAnimOpEvaluator.h"
#include "UAF/AnimOpCore/UAFCachedPoseKey.h"
#include "UAF/Attributes/UAFAttributeSchema.h"
#include "UAF/UAFCoWRef.h"
#include "UAF/AbstractSkeleton/LabelReference.h"
#include "UAF/ValueRuntime/BoneTransformType.h"
#include "UAF/ValueRuntime/Transformers/Transformer.h"
#include "UAF/ValueRuntime/Transformers/Validate.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "RewindDebugger/UAFTrace.h"
#include "UObject/StrongObjectPtr.h"

#define UE_API UAFANIMNODE_API

class UAbstractSkeletonSetBinding;
class UAbstractSkeletonLabelBinding;
class USkeleton;
struct FUAFLabelBinding;

namespace UE::UAF
{
	struct FUAFAnimOp;

	// A stack of FPoseValueBundle instances used when sampling sequences and blending their results
	// Their container instances will use the MemStack but internally they can use any allocator
	using FPoseValueBundleCoWRef = TUAFCoWRef<FPoseValueBundle, TMemStackAllocator<>>;
	extern UE_API const FUAFStackName VALUE_STACK_NAME;
	UE_UAF_REGISTER_STACK_TYPE(FPoseValueBundleCoWRef);

	/*
	 * FUAFAnimOpValueEvaluationContext
	 *
	 * Encapsulates the state that controls what values AnimOps should produce.
	 */
	class FUAFAnimOpValueEvaluationContext final
	{
	public:
		// Creates a context that evaluates the named set of the specified set binding
		// Returns an unset value if the binding has no schema for this skeletal mesh, or if that schema has no set with this name
		[[nodiscard]] static UE_API TOptional<FUAFAnimOpValueEvaluationContext> Create(TNonNullPtr<const UAbstractSkeletonSetBinding> SetBinding, TNonNullPtr<const UAbstractSkeletonLabelBinding> LabelBinding, const USkeletalMesh* SkeletalMesh, FName SetName);

		// Returns the abstract skeleton set binding asset we are evaluating with
		[[nodiscard]] TNonNullPtr<const UAbstractSkeletonSetBinding> GetSetBinding() const;

		// Returns the abstract skeleton label binding asset we are evaluating with
        [[nodiscard]] TNonNullPtr<const UAbstractSkeletonLabelBinding> GetLabelBinding() const;

		// Returns the concrete skeleton we are evaluating with, may be nullptr
		[[nodiscard]] const USkeleton* GetSkeleton() const;

		// Returns the skeletal mesh we are evaluating with, may be nullptr
		[[nodiscard]] const USkeletalMesh* GetSkeletalMesh() const;

		// Returns the named set we are currently evaluating with
		[[nodiscard]] const FNamedSetSchema& GetNamedSet() const;

		// Sets the named set
		// Returns true if we succeeded and the set exists in the current binding, false otherwise
		[[nodiscard]] UE_API bool SetNamedSet(FName SetName);

		// Sets the bone transform type
		void SetBoneTransformType(EBoneTransformType TransformType);

		// Returns the bone transform type
		EBoneTransformType GetBoneTransformType() const;

		// Returns the default attribute values for the current named set
		// Owned by the schema, which this context roots for its own lifetime
		[[nodiscard]] const FPoseValueBundle& GetDefaultAttributeValues() const;

		// Resolves an abstract label into a concrete attribute index for the binding data we're evaluating with
		// Returns invalid index if could not resolve label
		// This index should be cached where possible to avoid expensive lookup
		[[nodiscard]] FAttributeBindingIndex ResolveLabel(const FUAFLabelBinding& LabelBinding) const;

	private:
		FUAFAnimOpValueEvaluationContext(TNonNullPtr<const UAbstractSkeletonSetBinding> SetBinding, TNonNullPtr<const UAbstractSkeletonLabelBinding> LabelBinding, const USkeletalMesh* SkeletalMesh, TNonNullPtr<const UUAFAttributeSchema> AttributeSchema, TNonNullPtr<const FNamedSetSchema> NamedSet);

		// The set binding we are evaluating with, never null
		const UAbstractSkeletonSetBinding* SetBinding;

		// The label binding we are evaluating with, never null
		const UAbstractSkeletonLabelBinding* LabelBinding;

		// The target skeletal mesh with are evaluating with, may be nullptr
		const USkeletalMesh* SkeletalMesh = nullptr;

		// The target skeleton we are evaluating with
		const USkeleton* Skeleton = nullptr;

		// Rooted for the lifetime of this context.
		// The binding's schema cache is otherwise the only thing keeping the schema alive.
		TStrongObjectPtr<const UUAFAttributeSchema> AttributeSchema;

		// Named set instance to produce an output for, never null
		const FNamedSetSchema* NamedSet;

		// Default values as specified by the current set binding and named set, never null
		const FPoseValueBundle* DefaultAttributeValues;

		// The current transform type we evaluate with
		EBoneTransformType BoneTransformType = DEFAULT_BONE_TRANSFORM_TYPE;
	};

	/*
	 * FUAFAnimOpValueEvaluator
	 *
	 * The AnimOp value evaluator provides the necessary machinery for value evaluation.
	 */
	class FUAFAnimOpValueEvaluator : public FUAFAnimOpEvaluator
	{
	public:
		// The root context is what the evaluator falls back to, so it has to be built up front, see FUAFAnimOpValueEvaluationContext::Create
		UE_API FUAFAnimOpValueEvaluator(UObject* HostObject, FUAFAnimOpValueEvaluationContext&& RootContext, int32 CurrentLOD);

		// Returns the evaluation stack for value bundles
		// Entries are Copy-on-Write references, so write access to an entry is not write access to the pose it
		// references, and PeekMutable() costs nothing by itself. Only TUAFCoWRef::GetMutable() can fork a pose
		// away from the value it shares. Prefer Peek() when an op only reads, so that the reference it hands
		// back cannot be written through at all
		[[nodiscard]] TUAFStack<FPoseValueBundleCoWRef>& GetEvaluationStack();
		[[nodiscard]] const TUAFStack<FPoseValueBundleCoWRef>& GetEvaluationStack() const;

		// Returns the evaluation context that controls what values we produce
		[[nodiscard]] UE_API const FUAFAnimOpValueEvaluationContext& GetActiveEvaluationContext() const;

		// Returns the named set we are currently evaluating with
		// The evaluator only ever holds valid contexts, so this always resolves
		[[nodiscard]] UE_API const FNamedSetSchema& GetActiveNamedSet() const;

		// Pushes a new binding and named set to evaluate with
		// Returns true if we succeeded and the set exists in the specified binding, false otherwise
		[[nodiscard]] UE_API bool PushEvaluationContext(TNonNullPtr<const UAbstractSkeletonSetBinding> SetBinding, TNonNullPtr<const UAbstractSkeletonLabelBinding> LabelBinding, const USkeletalMesh* SkeletalMesh, FName SetName);

		// Pushes a new named set to evaluate with
		// Returns true if we succeeded and the set exists in the currently active binding, false otherwise
		[[nodiscard]] UE_API bool PushEvaluationContext(FName SetName);

		// Pushes a new transform type to evaluate with
		UE_API void PushEvaluationContext(EBoneTransformType TransformType);

		// Pops the current active evaluation context
		// Returns whether or not we succeeded (we need to retain at least one named set)
		UE_API bool PopEvaluationContext();

		// Returns the current LOD
		[[nodiscard]] int32 GetCurrentLOD() const;

		// Returns the value transformer map
		[[nodiscard]] const FValueTransformerMapPtr& GetTransformerMap() const;
		
		// Caches a pose value bundle under the specified key for the duration of this evaluation pass.
		// Each key may be written once per pass. Subsequent writes are ignored and logged as a warning.
		UE_API void CachePose(const FUAFCachedPoseKey& InKey, FPoseValueBundleCoWRef&& Value);

		// Returns a cached pose, or nullptr if the key is absent. The returned pointer may be invalidated
		// by subsequent cache insertions and must not be retained beyond the current evaluation pass.
		[[nodiscard]] UE_API const FPoseValueBundleCoWRef* FindCachedPose(const FUAFCachedPoseKey& InKey) const;

#if UE_UAF_VALIDATE_MAPPED_VALUES
		// Checks the value on top of the evaluation stack for NaN and non-normalized rotations, call it after an AnimOp evaluated its values.
		// The normalization check is skipped for AnimOps that declare they produce unnormalized rotations (see FUAFAnimOp::ProducesUnnormalizedRotations).
		// AnimOps without EvaluateValues and lists (already validated per contained AnimOp) are skipped. UAF.ValidateAnimOpOutput disables the check.
		// Invalid values spread to every AnimOp that follows, so only the first AnimOp that produced one is reported.
		UE_API void ValidateAnimOpOutput(const FUAFAnimOp& AnimOp);

		// Returns the first AnimOp that produced invalid values during this evaluation pass, nullptr if none did
		// The AnimOp is only guaranteed to be alive for the duration of the evaluation pass
		[[nodiscard]] const FUAFAnimOp* GetFirstInvalidAnimOp() const;
#endif

#if UAF_TRACE_ENABLED
		// Shared per-frame debug context copied from the update pass for value tracing
		FUAFAnimDebugContext DebugContext;
#endif
		
	private:
		// The main evaluation stack for values
		TUAFStack<FPoseValueBundleCoWRef> EvaluationStack;

		// The internal context that controls what values we are producing
		TArray<FUAFAnimOpValueEvaluationContext> EvaluationContextStack;
		
		// Poses cached by ops during the current evaluation pass
		TMap<FUAFCachedPoseKey, FPoseValueBundleCoWRef> CachedPoses;

		// Shared map of value transformers
		FValueTransformerMapPtr ValueTransformerMap;

		// Current LOD we are evaluating at
		int32 CurrentLOD = 0;

#if UE_UAF_VALIDATE_MAPPED_VALUES
		// The first AnimOp that produced invalid values during this evaluation pass
		const FUAFAnimOp* FirstInvalidAnimOp = nullptr;
#endif
	};

	//////////////////////////////////////////////////////////////////////////
	// Inline implementation

	inline TNonNullPtr<const UAbstractSkeletonSetBinding> FUAFAnimOpValueEvaluationContext::GetSetBinding() const
	{
		return SetBinding;
	}

	inline TNonNullPtr<const UAbstractSkeletonLabelBinding> FUAFAnimOpValueEvaluationContext::GetLabelBinding() const
	{
		return LabelBinding;
	}

	inline const USkeleton* FUAFAnimOpValueEvaluationContext::GetSkeleton() const
	{
		return Skeleton;
	}

	inline const USkeletalMesh* FUAFAnimOpValueEvaluationContext::GetSkeletalMesh() const
	{
		return SkeletalMesh;
	}

	inline const FNamedSetSchema& FUAFAnimOpValueEvaluationContext::GetNamedSet() const
	{
		return *NamedSet;
	}

	inline void FUAFAnimOpValueEvaluationContext::SetBoneTransformType(EBoneTransformType TransformType)
	{
		BoneTransformType = TransformType;
	}

	inline EBoneTransformType FUAFAnimOpValueEvaluationContext::GetBoneTransformType() const
	{
		return BoneTransformType;
	}

	inline const FPoseValueBundle& FUAFAnimOpValueEvaluationContext::GetDefaultAttributeValues() const
	{
		return *DefaultAttributeValues;
	}

	inline TUAFStack<FPoseValueBundleCoWRef>& FUAFAnimOpValueEvaluator::GetEvaluationStack()
	{
		return EvaluationStack;
	}

	inline const TUAFStack<FPoseValueBundleCoWRef>& FUAFAnimOpValueEvaluator::GetEvaluationStack() const
	{
		return EvaluationStack;
	}

	inline int32 FUAFAnimOpValueEvaluator::GetCurrentLOD() const
	{
		return CurrentLOD;
	}

	inline const FValueTransformerMapPtr& FUAFAnimOpValueEvaluator::GetTransformerMap() const
	{
		return ValueTransformerMap;
	}

#if UE_UAF_VALIDATE_MAPPED_VALUES
	inline const FUAFAnimOp* FUAFAnimOpValueEvaluator::GetFirstInvalidAnimOp() const
	{
		return FirstInvalidAnimOp;
	}
#endif
}

#undef UE_API
