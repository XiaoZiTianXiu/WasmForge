// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TestHarness.h"

#include "Animation/Skeleton.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "HierarchyTable.h"
#include "Misc/NotNull.h"
#include "SkeletonHierarchyTableType.h"
#include "Templates/UniquePtr.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonLabelBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetBinding.h"
#include "UAF/AbstractSkeleton/AbstractSkeletonSetCollection.h"
#include "UAF/AnimOpCore/UAFAnimOpValueEvaluator.h"
#include "UAF/BlendMask/UAFAbstractBlendMask.h"
#include "UAF/BlendMask/UAFSkeletonBlendMask.h"
#include "UAF/BlendProfile/UAFBlendProfile.h"
#include "UAF/ValueRuntime/PoseValueBundle.h"
#include "UObject/NameTypes.h"
#include "UObject/StrongObjectPtr.h"

#include <catch2/catch_approx.hpp>

namespace UE::UAF
{
	struct FUAFAnimOp;
	struct FUAFBlendTwoPerValueAnimOp;
}

namespace UE::UAF::Tests
{
	// Friend of UUAFBlendProfile.
	// Fills a transient profile from a table the same way saving the asset in the editor does.
	struct FUAFBlendProfileTests
	{
		static void InitFromTable(TNotNull<UUAFBlendProfile*> BlendProfile, TNotNull<UHierarchyTable*> Table, EUAFBlendProfileType Type);
	};

	// Friend of UUAFSkeletonBlendMask.
	// Fills a transient mask from a table the same way saving the asset in the editor does.
	struct FUAFSkeletonBlendMaskTests
	{
		static void InitFromTable(TNotNull<UUAFSkeletonBlendMask*> BlendMask, TNotNull<UHierarchyTable*> Table);
	};

	// Friend of UUAFAbstractBlendMask.
	// Binds a transient mask to a set collection with set weights the editor would author.
	struct FUAFAbstractBlendMaskTests
	{
		static void Init(TNotNull<UUAFAbstractBlendMask*> BlendMask, TNotNull<UAbstractSkeletonSetCollection*> SetCollection, TArray<FUAFNamedSetWeight> SetWeights);
	};
}

namespace UE::UAF::Tests::PerValueBlend
{
	inline const FName RootBoneName("Root");
	inline const FName PelvisBoneName("Pelvis");
	inline const FName SpineBoneName("Spine");
	inline const FName HeadBoneName("Head");

	inline const FName CurveWithEntryName("CurveWithEntry");
	inline const FName CurveWithoutEntryName("CurveWithoutEntry");
	inline const FName TransformWithEntryName("TransformWithEntry");
	inline const FName TransformWithoutEntryName("TransformWithoutEntry");
	inline const FName VectorWithEntryName("VectorWithEntry");
	inline const FName VectorWithoutEntryName("VectorWithoutEntry");

	// Not part of the schema, so it is blended as an unbound value.
	inline const FName UnboundVectorName("UnboundVector");

	// Asymmetric, so swapping the inputs or inverting the weight is caught.
	inline constexpr float GlobalWeightB = 0.25f;

	[[nodiscard]] Catch::Approx ApproxWeight(double ExpectedWeight);

	// Read back the weight a blended value received from input B.
	// Input A holds zeroes and input B holds ones, so a blended value equals that weight.
	[[nodiscard]] float GetBoneWeightB(const FPoseValueBundle& Output, FName BoneName);
	[[nodiscard]] float GetCurveWeightB(const FPoseValueBundle& Output, FName CurveName);
	[[nodiscard]] float GetTransformAttributeWeightB(const FPoseValueBundle& Output, FName AttributeName);
	[[nodiscard]] float GetVectorAttributeWeightB(const FPoseValueBundle& Output, FName AttributeName);
	[[nodiscard]] float GetUnboundVectorWeightB(const FPoseValueBundle& Output, FName AttributeName);

	[[nodiscard]] FTransform GetBoneTransform(const FPoseValueBundle& Pose, FName BoneName);

	// A named set and the bones or attributes bound to it.
	struct FSetDesc
	{
		FName SetName;
		FName ParentSetName;
		TArray<FName> Members;
	};

	// The weight an abstract blend mask gives a named set.
	struct FSetWeightDesc
	{
		FName SetName;
		float Weight = 0.0f;
	};

	// A live evaluator over a four bone chain whose set also carries curves and attributes of several types.
	// Everything is bound before the evaluator bakes its schema.
	// Bones and attributes are only in the everything set unless one of the named sets lists them.
	struct FPerValueEvaluatorFixture
	{
		explicit FPerValueEvaluatorFixture(TConstArrayView<FSetDesc> Sets = {});

		// Input A is all zeroes and input B is all ones.
		[[nodiscard]] FPoseValueBundleStack MakePose(float Value) const;

		// Blends input A into input B and returns the output.
		[[nodiscard]] FPoseValueBundleCoWRef Blend(FUAFBlendTwoPerValueAnimOp& Op);

		// Runs a two input op on the given inputs and returns the output.
		[[nodiscard]] FPoseValueBundleCoWRef Blend(FUAFAnimOp& Op, FPoseValueBundleCoWRef&& InputA, FPoseValueBundleCoWRef&& InputB);

		// Set weights must list every set, parents first, like the editor authors them.
		[[nodiscard]] TStrongObjectPtr<UUAFAbstractBlendMask> MakeAbstractBlendMask(TConstArrayView<FSetWeightDesc> SetWeights) const;

		TStrongObjectPtr<UAbstractSkeletonSetCollection> SetCollection;
		TStrongObjectPtr<USkeleton> Skeleton;
		TStrongObjectPtr<UAbstractSkeletonSetBinding> Binding;
		TStrongObjectPtr<UAbstractSkeletonLabelBinding> LabelBinding;
		TUniquePtr<FUAFAnimOpValueEvaluator> Evaluator;
	};

	// The table a blend profile or skeleton blend mask asset authors for a skeleton.
	// Bones are added in skeleton order because the flattened bone weights are read by entry index.
	// Only the root starts with its own value of 1, every other entry inherits from its parent until it is given one.
	class FSkeletonTable
	{
	public:
		void AddCurve(FName CurveName, FName ParentBoneName);
		void AddAttribute(FName AttributeName, FName ParentBoneName);
		void SetValue(FName EntryName, float Value);

	protected:
		FSkeletonTable(TNotNull<USkeleton*> Skeleton, TNotNull<const UScriptStruct*> ElementType);

		TStrongObjectPtr<UHierarchyTable> Table;

	private:
		void AddEntry(FName EntryName, int32 ParentIndex, ESkeletonHierarchyTable_TablePayloadEntryType EntryType);
		[[nodiscard]] int32 FindEntryIndex(FName EntryName) const;
	};

	class FBlendProfileTable : public FSkeletonTable
	{
	public:
		explicit FBlendProfileTable(TNotNull<USkeleton*> Skeleton);

		[[nodiscard]] TStrongObjectPtr<UUAFBlendProfile> MakeBlendProfile(EUAFBlendProfileType Type) const;
	};

	class FSkeletonBlendMaskTable : public FSkeletonTable
	{
	public:
		explicit FSkeletonBlendMaskTable(TNotNull<USkeleton*> Skeleton);

		[[nodiscard]] TStrongObjectPtr<UUAFSkeletonBlendMask> MakeBlendMask() const;
	};
}
