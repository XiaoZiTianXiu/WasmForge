// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"
#include "Rendering/SkinWeightProfile.h"
#include "Rendering/SkinWeightVertexBuffer.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace UE::SkinWeightProfile::Tests
{
	static FSkinWeightInfo MakeWeights(TConstArrayView<FBoneIndexType> Bones, TConstArrayView<uint16> Weights)
	{
		FSkinWeightInfo Info;
		FMemory::Memzero(Info);
		for (int32 InfluenceIndex = 0; InfluenceIndex < Bones.Num(); ++InfluenceIndex)
		{
			Info.InfluenceBones[InfluenceIndex] = Bones[InfluenceIndex];
			Info.InfluenceWeights[InfluenceIndex] = Weights[InfluenceIndex];
		}
		return Info;
	}

	static void InitBuffer(FSkinWeightVertexBuffer& Buffer, uint32 MaxBoneInfluences, bool bUse16BitBoneIndex, bool bUse16BitBoneWeight, const TArray<FSkinWeightInfo>& Weights)
	{
		Buffer.SetNeedsCPUAccess(true);
		Buffer.SetMaxBoneInfluences(MaxBoneInfluences);
		Buffer.SetUse16BitBoneIndex(bUse16BitBoneIndex);
		Buffer.SetUse16BitBoneWeight(bUse16BitBoneWeight);
		Buffer = Weights;
	}

	// Packs the overrides the way the profile build does: NumWeightsPerVertex slots per overridden vertex, in the buffer's widths.
	static FRuntimeSkinWeightProfileData MakeProfile(const FSkinWeightVertexBuffer& Buffer, const TArray<TPair<uint32, FSkinWeightInfo>>& Overrides)
	{
		const uint32 BoneIndexByteSize = Buffer.GetBoneIndexByteSize();
		const uint32 BoneWeightByteSize = Buffer.GetBoneWeightByteSize();

		FRuntimeSkinWeightProfileData Profile;
		Profile.NumWeightsPerVertex = static_cast<uint8>(Buffer.GetMaxBoneInfluences());

		for (const TPair<uint32, FSkinWeightInfo>& Override : Overrides)
		{
			Profile.VertexIndexToInfluenceOffset.Add(Override.Key, Profile.VertexIndexToInfluenceOffset.Num());

			for (int32 InfluenceIndex = 0; InfluenceIndex < Profile.NumWeightsPerVertex; ++InfluenceIndex)
			{
				const FBoneIndexType Bone = Override.Value.InfluenceBones[InfluenceIndex];
				const uint16 Weight = Override.Value.InfluenceWeights[InfluenceIndex];

				const int32 BoneOffset = Profile.BoneIDs.AddZeroed(BoneIndexByteSize);
				FMemory::Memcpy(&Profile.BoneIDs[BoneOffset], &Bone, BoneIndexByteSize);

				const int32 WeightOffset = Profile.BoneWeights.AddZeroed(BoneWeightByteSize);
				if (BoneWeightByteSize == sizeof(uint16))
				{
					FMemory::Memcpy(&Profile.BoneWeights[WeightOffset], &Weight, sizeof(uint16));
				}
				else
				{
					Profile.BoneWeights[WeightOffset] = static_cast<uint8>(Weight >> 8);
				}
			}
		}

		return Profile;
	}

	static bool AreWeightsEqual(const FSkinWeightInfo& A, const FSkinWeightInfo& B)
	{
		return FMemory::Memcmp(&A, &B, sizeof(FSkinWeightInfo)) == 0;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
	FSkinWeightProfileApplyOverridesTest,
	"System.Engine.SkinWeightProfile.ApplyOverrides",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::EngineFilter)

bool FSkinWeightProfileApplyOverridesTest::RunTest(const FString& Parameters)
{
	using namespace UE::SkinWeightProfile::Tests;

	// Overrides change the influence counts of vertices 0 (1 -> 3) and 2 (4 -> 1); vertex 1 keeps its base weights.
	const TArray<FSkinWeightInfo> BaseWeights = {
		MakeWeights({ 3 }, { 65535 }),
		MakeWeights({ 1, 2 }, { 32768, 32767 }),
		MakeWeights({ 4, 5, 6, 7 }, { 16384, 16384, 16384, 16383 }),
	};
	const TArray<TPair<uint32, FSkinWeightInfo>> Overrides = {
		{ 0, MakeWeights({ 5, 6, 7 }, { 30000, 20000, 15535 }) },
		{ 2, MakeWeights({ 9 }, { 65535 }) },
	};

	struct FCase
	{
		const TCHAR* Name;
		uint32 MaxBoneInfluences;
		bool bUse16BitBoneIndex;
		bool bUse16BitBoneWeight;
		bool bAppliesDefault;
	};
	const FCase Cases[] = {
		{ TEXT("Variable, 8-bit indices, 8-bit weights"), MAX_TOTAL_INFLUENCES, false, false, false },
		{ TEXT("Variable, 16-bit indices, 8-bit weights"), MAX_TOTAL_INFLUENCES, true, false, false },
		{ TEXT("Variable, 8-bit indices, 16-bit weights"), MAX_TOTAL_INFLUENCES, false, true, false },
		{ TEXT("Variable, 16-bit indices, 16-bit weights"), MAX_TOTAL_INFLUENCES, true, true, false },
		{ TEXT("Variable, default profile"), MAX_TOTAL_INFLUENCES, true, true, true },
		{ TEXT("Fixed, 4 influences"), 4, false, true, false },
		{ TEXT("Fixed, default profile"), 4, false, true, true },
	};

	for (const FCase& Case : Cases)
	{
		FSkinWeightVertexBuffer Base;
		InitBuffer(Base, Case.MaxBoneInfluences, Case.bUse16BitBoneIndex, Case.bUse16BitBoneWeight, BaseWeights);

		const bool bExpectsVariable = (Case.MaxBoneInfluences > 4);
		if (Base.GetVariableBonesPerVertex() != bExpectsVariable)
		{
			AddWarning(FString::Printf(TEXT("%s: skipped, the project's unlimited bone influence setting gives a different layout."), Case.Name));
			continue;
		}

		TArray<FSkinWeightInfo> ExpectedWeights = BaseWeights;
		for (const TPair<uint32, FSkinWeightInfo>& Override : Overrides)
		{
			ExpectedWeights[Override.Key] = Override.Value;
		}

		FSkinWeightVertexBuffer Expected;
		InitBuffer(Expected, Case.MaxBoneInfluences, Case.bUse16BitBoneIndex, Case.bUse16BitBoneWeight, ExpectedWeights);

		const FRuntimeSkinWeightProfileData Profile = MakeProfile(Base, Overrides);

		FSkinWeightVertexBuffer Overridden;
		Overridden.SetNeedsCPUAccess(true);
		Overridden.CopyMetaData(Base);
		Overridden.CopySkinWeightRawDataFromBuffer(Base.GetDataVertexBuffer()->GetWeightData(), Base.GetLookupVertexBuffer()->GetLookupData(), Base.GetNumVertices());
		if (Case.bAppliesDefault)
		{
			Profile.ApplyDefaultOverride(&Overridden);
		}
		else
		{
			Profile.ApplyOverrides(&Overridden);
		}

		TestEqual(FString::Printf(TEXT("%s: vertex count"), Case.Name), Overridden.GetNumVertices(), Expected.GetNumVertices());

		for (int32 VertexIndex = 0; VertexIndex < BaseWeights.Num(); ++VertexIndex)
		{
			const FSkinWeightInfo OverriddenWeights = Overridden.GetVertexSkinWeights(VertexIndex);
			const FSkinWeightInfo ExpectedVertexWeights = Expected.GetVertexSkinWeights(VertexIndex);
			TestTrue(FString::Printf(TEXT("%s: vertex %d weights"), Case.Name, VertexIndex), AreWeightsEqual(OverriddenWeights, ExpectedVertexWeights));

			if (!bExpectsVariable)
			{
				continue;
			}

			uint32 OverriddenOffset = 0;
			uint32 OverriddenCount = 0;
			Overridden.GetVertexInfluenceOffsetCount(VertexIndex, OverriddenOffset, OverriddenCount);

			uint32 ExpectedOffset = 0;
			uint32 ExpectedCount = 0;
			Expected.GetVertexInfluenceOffsetCount(VertexIndex, ExpectedOffset, ExpectedCount);

			TestEqual(FString::Printf(TEXT("%s: vertex %d influence count"), Case.Name, VertexIndex), OverriddenCount, ExpectedCount);
			TestEqual(FString::Printf(TEXT("%s: vertex %d influence offset"), Case.Name, VertexIndex), OverriddenOffset, ExpectedOffset);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
