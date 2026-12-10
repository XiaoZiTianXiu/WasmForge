// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

// Coverage tests for Pose Search database / schema / index behaviour as used by UAF Motion Matching.
// Content independent: sequences, schemas and databases are built in code on /Engine/EngineMeshes/SkeletalCube.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "UAFCoverageCommon.h"

#include "CQTest.h"
#include "UAFPoseSearchTestTypes.h"

#include "AnimNode/MotionMatchingNode.h"
#include "IObjectChooser.h"
#include "PoseSearch/PoseSearchContext.h"
#include "PoseSearch/PoseSearchDerivedDataKey.h"
#include "PoseSearch/PoseSearchFeatureChannel_Heading.h"
#include "PoseSearch/PoseSearchFeatureChannel_Trajectory.h"
#include "PoseSearch/PoseSearchFeatureChannel_Velocity.h"
#include "PoseSearch/PoseSearchHistory.h"
#include "PoseSearch/PoseSearchIndex.h"
#include "PoseSearch/PoseSearchInteractionAsset.h"
#include "PoseSearch/PoseSearchLibrary.h"
#include "PoseSearch/PoseSearchNormalizationSet.h"
#include "PoseSearch/PoseSearchRole.h"
#include "UAFAnimNodeDescFactory.h"
#include "Animation/AnimTypes.h"
#include "Animation/MirrorDataTable.h"
#include "Animation/TrajectoryTypes.h"
#include "Interfaces/IPluginManager.h"
#include "Misc/MemStack.h"

namespace UE::UAF::Coverage::PoseSearch
{
	using namespace UE::UAF::Coverage::PoseSearchHarness;
	using UE::PoseSearch::EAsyncBuildIndexResult;
	using UE::PoseSearch::FSearchIndex;
	using UE::PoseSearch::FSearchIndexAsset;

	static FVector SwingOffset(float InTime)
	{
		return FVector(10.0 * FMath::Sin(InTime * UE_TWO_PI), 0.0, 0.0);
	}

	static const FSearchIndexAsset* FindIndexAsset(const FSearchIndex& InIndex, int32 InSourceAssetIdx)
	{
		for (const FSearchIndexAsset& Asset : InIndex.Assets)
		{
			if (Asset.GetSourceAssetIdx() == InSourceAssetIdx)
			{
				return &Asset;
			}
		}
		return nullptr;
	}

	// Sum of the user weights after normalization: WeightsSqrt holds sqrt(w)/deviation for dims with a deviation
	static double SumNormalizedWeights(const FSearchIndex& InIndex)
	{
		double Sum = 0.0;
		for (int32 Dim = 0; Dim < InIndex.WeightsSqrt.Num(); ++Dim)
		{
			const float Deviation = InIndex.DeviationEditorOnly.IsValidIndex(Dim) ? InIndex.DeviationEditorOnly[Dim] : 0.f;
			const double Root = Deviation > UE_SMALL_NUMBER ? InIndex.WeightsSqrt[Dim] * Deviation : InIndex.WeightsSqrt[Dim];
			Sum += Root * Root;
		}
		return Sum;
	}

	static double NormalizedWeightAt(const FSearchIndex& InIndex, int32 InDim)
	{
		const float Deviation = InIndex.DeviationEditorOnly.IsValidIndex(InDim) ? InIndex.DeviationEditorOnly[InDim] : 0.f;
		const double Root = Deviation > UE_SMALL_NUMBER ? InIndex.WeightsSqrt[InDim] * Deviation : InIndex.WeightsSqrt[InDim];
		return Root * Root;
	}
}

TEST_CLASS(FUAFPoseSearchIndexTests, "Animation.UAF.Coverage.PoseSearch.Index")
{
	USkeletalMesh* Mesh = nullptr;
	USkeleton* Skeleton = nullptr;
	FName ChildBone;

	BEFORE_EACH()
	{
		using namespace UE::UAF::Coverage::PoseSearchHarness;
		Mesh = LoadCubeMesh();
		ASSERT_THAT(IsNotNull(Mesh));
		Skeleton = Mesh->GetSkeleton();
		ASSERT_THAT(IsNotNull(Skeleton));
		ChildBone = ChildBoneName(Skeleton);
		ASSERT_THAT(IsTrue(ChildBone != NAME_None));
	}

	AFTER_EACH()
	{
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	}

	// CovID: G3-155 - Exclude last 0.3 s of non-looping clips; looping clips searchable all around
	TEST_METHOD(NonLoopingTail_IsExcluded_LoopingClip_IsFullyIndexed)
	{
		using namespace UE::UAF::Coverage::PoseSearch;

		UAnimSequence* NonLooping = MakeSequence(Skeleton, TEXT("Cov_Start"), 30, /*bLoop=*/false, SwingOffset);
		UAnimSequence* Looping = MakeSequence(Skeleton, TEXT("Cov_Loop"), 30, /*bLoop=*/true, SwingOffset);
		UPoseSearchSchema* Schema = MakeSchema(Skeleton);
		AddPositionChannel(Schema, ChildBone, 1.f);
		FinalizeSchema(Schema);
		UPoseSearchDatabase* Database = MakeDatabase(Schema, { NonLooping, Looping });

		// The default exclusion is the documented 0.3 s tail
		ASSERT_THAT(IsNear(-0.3f, Database->ExcludeFromDatabaseParameters.Max, UE_KINDA_SMALL_NUMBER));
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(Database))));

		const FSearchIndex& Index = Database->GetSearchIndex();
		const FSearchIndexAsset* NonLoopingAsset = FindIndexAsset(Index, 0);
		const FSearchIndexAsset* LoopingAsset = FindIndexAsset(Index, 1);
		ASSERT_THAT(IsNotNull(NonLoopingAsset));
		ASSERT_THAT(IsNotNull(LoopingAsset));

		const float SampleInterval = 1.f / Schema->SampleRate;
		ASSERT_THAT(IsFalse(NonLoopingAsset->IsLooping()));
		ASSERT_THAT(IsNear(0.f, NonLoopingAsset->GetFirstSampleTime(Schema->SampleRate), 1e-4f));
		// Nothing past PlayLength - 0.3 s (1.0 - 0.3) is indexed, and the range reaches to within one sample of it
		ASSERT_THAT(IsTrue(NonLoopingAsset->GetLastSampleTime(Schema->SampleRate) <= 0.7f + 1e-3f));
		ASSERT_THAT(IsTrue(NonLoopingAsset->GetLastSampleTime(Schema->SampleRate) >= 0.7f - SampleInterval - 1e-3f));

		ASSERT_THAT(IsTrue(LoopingAsset->IsLooping()));
		ASSERT_THAT(IsNear(0.f, LoopingAsset->GetFirstSampleTime(Schema->SampleRate), 1e-4f));
		ASSERT_THAT(IsNear(1.f, LoopingAsset->GetLastSampleTime(Schema->SampleRate), 1e-3f));
		ASSERT_THAT(AreEqual(31, LoopingAsset->GetNumPoses()));
	}

	// CovID: G3-165 - Database animation options: enabled flag, Disable Reselection, per-asset pose counts
	TEST_METHOD(DatabaseAnimationOptions_PoseCountsMatchTheEnabledAssets)
	{
		using namespace UE::UAF::Coverage::PoseSearch;

		UAnimSequence* OneSecond = MakeSequence(Skeleton, TEXT("Cov_1s"), 30, true, SwingOffset);
		UAnimSequence* TwoSeconds = MakeSequence(Skeleton, TEXT("Cov_2s"), 60, true, SwingOffset);
		UAnimSequence* Disabled = MakeSequence(Skeleton, TEXT("Cov_Disabled"), 30, true, SwingOffset);
		UPoseSearchSchema* Schema = MakeSchema(Skeleton);
		AddPositionChannel(Schema, ChildBone, 1.f);
		FinalizeSchema(Schema);
		UPoseSearchDatabase* Database = MakeDatabase(Schema, { OneSecond, TwoSeconds, Disabled });
		{ FPoseSearchDatabaseAnimationAsset Entry = *Database->GetDatabaseAnimationAsset(1); Entry.bDisableReselection = true; Database->SetAnimationAssetAt(Entry, 1); }
		{ FPoseSearchDatabaseAnimationAsset Entry = *Database->GetDatabaseAnimationAsset(2); Entry.bEnabled = false; Database->SetAnimationAssetAt(Entry, 2); }

		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(Database))));
		const FSearchIndex& Index = Database->GetSearchIndex();

		const FSearchIndexAsset* OneSecondAsset = FindIndexAsset(Index, 0);
		const FSearchIndexAsset* TwoSecondsAsset = FindIndexAsset(Index, 1);
		ASSERT_THAT(IsNotNull(OneSecondAsset));
		ASSERT_THAT(IsNotNull(TwoSecondsAsset));
		// A disabled entry contributes no poses
		ASSERT_THAT(IsNull(FindIndexAsset(Index, 2)));

		// Looping assets sample [0, PlayLength] inclusive at the schema rate
		ASSERT_THAT(AreEqual(31, OneSecondAsset->GetNumPoses()));
		ASSERT_THAT(AreEqual(61, TwoSecondsAsset->GetNumPoses()));
		ASSERT_THAT(AreEqual(31 + 61, Index.GetNumPoses()));

		ASSERT_THAT(IsFalse(OneSecondAsset->IsDisableReselection()));
		ASSERT_THAT(IsTrue(TwoSecondsAsset->IsDisableReselection()));
		ASSERT_THAT(IsFalse(OneSecondAsset->IsMirrored()));
	}

	// CovID: G3-160 - Schema sample rate sizes the index; Normalize makes the user weights sum to 1 and keeps their ratios
	TEST_METHOD(SchemaSampleRateAndChannelWeights_AreAppliedToTheIndex)
	{
		using namespace UE::UAF::Coverage::PoseSearch;

		UAnimSequence* Loop = MakeSequence(Skeleton, TEXT("Cov_Weights"), 30, true, SwingOffset);

		auto MakeLocomotionLikeSchema = [this](int32 InSampleRate, EPoseSearchDataPreprocessor InPreprocessor, UPoseSearchFeatureChannel_Position*& OutPosition, UPoseSearchFeatureChannel_Velocity*& OutVelocity)
		{
			UPoseSearchSchema* Schema = MakeSchema(Skeleton, InSampleRate);
			Schema->DataPreprocessor = InPreprocessor;

			// PSS_Locomotion-style weights: trajectory 2, position 1, velocity 0.6, heading 0.4
			UPoseSearchFeatureChannel_Trajectory* Trajectory = NewObject<UPoseSearchFeatureChannel_Trajectory>(Schema);
			Trajectory->Weight = 2.f;
			FPoseSearchTrajectorySample& Future = Trajectory->Samples.AddDefaulted_GetRef();
			Future.Offset = 0.35f;
			Future.Flags = int32(EPoseSearchTrajectoryFlags::Position);
			Schema->AddChannel(Trajectory);

			OutPosition = AddPositionChannel(Schema, ChildBone, 1.f);

			OutVelocity = NewObject<UPoseSearchFeatureChannel_Velocity>(Schema);
			OutVelocity->Bone.BoneName = ChildBone;
			OutVelocity->Weight = 0.6f;
			Schema->AddChannel(OutVelocity);

			UPoseSearchFeatureChannel_Heading* Heading = NewObject<UPoseSearchFeatureChannel_Heading>(Schema);
			Heading->Bone.BoneName = ChildBone;
			Heading->Weight = 0.4f;
			Schema->AddChannel(Heading);

			FinalizeSchema(Schema);
			return Schema;
		};

		UPoseSearchFeatureChannel_Position* Position30 = nullptr;
		UPoseSearchFeatureChannel_Velocity* Velocity30 = nullptr;
		UPoseSearchSchema* Schema30 = MakeLocomotionLikeSchema(30, EPoseSearchDataPreprocessor::Normalize, Position30, Velocity30);
		ASSERT_THAT(IsTrue(Schema30->SchemaCardinality > 0));
		UPoseSearchDatabase* Database30 = MakeDatabase(Schema30, { Loop });
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(Database30))));

		UPoseSearchFeatureChannel_Position* Position60 = nullptr;
		UPoseSearchFeatureChannel_Velocity* Velocity60 = nullptr;
		UPoseSearchSchema* Schema60 = MakeLocomotionLikeSchema(60, EPoseSearchDataPreprocessor::Normalize, Position60, Velocity60);
		UPoseSearchDatabase* Database60 = MakeDatabase(Schema60, { Loop });
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(Database60))));

		// Higher sample rate, bigger index: 1 s looping sampled inclusive
		ASSERT_THAT(AreEqual(31, Database30->GetSearchIndex().GetNumPoses()));
		ASSERT_THAT(AreEqual(61, Database60->GetSearchIndex().GetNumPoses()));

		// Normalize: the user weights are rescaled to sum to 1
		const FSearchIndex& Index30 = Database30->GetSearchIndex();
		ASSERT_THAT(AreEqual(Schema30->SchemaCardinality, Index30.WeightsSqrt.Num()));
		ASSERT_THAT(IsNear(1.0, SumNormalizedWeights(Index30), 1e-3));
		// ...keeping the authored ratio between channels (position 1 : velocity 0.6)
		const double PositionWeight = NormalizedWeightAt(Index30, Position30->GetChannelDataOffset());
		const double VelocityWeight = NormalizedWeightAt(Index30, Velocity30->GetChannelDataOffset());
		ASSERT_THAT(IsTrue(VelocityWeight > 0.0));
		ASSERT_THAT(IsNear(1.0 / 0.6, PositionWeight / VelocityWeight, 1e-3));

		// None: weights are used as authored (no rescale, no deviation)
		UPoseSearchFeatureChannel_Position* PositionNone = nullptr;
		UPoseSearchFeatureChannel_Velocity* VelocityNone = nullptr;
		UPoseSearchSchema* SchemaNone = MakeLocomotionLikeSchema(30, EPoseSearchDataPreprocessor::None, PositionNone, VelocityNone);
		UPoseSearchDatabase* DatabaseNone = MakeDatabase(SchemaNone, { Loop });
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(DatabaseNone))));
		const FSearchIndex& IndexNone = DatabaseNone->GetSearchIndex();
		ASSERT_THAT(IsNear(1.0, double(FMath::Square(IndexNone.WeightsSqrt[PositionNone->GetChannelDataOffset()])), 1e-4));
		ASSERT_THAT(IsNear(0.6, double(FMath::Square(IndexNone.WeightsSqrt[VelocityNone->GetChannelDataOffset()])), 1e-4));
	}

	// CovID: G3-148 - Negative: Mirror Option set but the schema has no mirror data table
	TEST_METHOD(MirroredOnlyWithoutMirrorTable_FailsTheBuildWithAClearError)
	{
		using namespace UE::UAF::Coverage::PoseSearch;

		UAnimSequence* Loop = MakeSequence(Skeleton, TEXT("Cov_Mirror"), 30, true, SwingOffset);
		UPoseSearchSchema* Schema = MakeSchema(Skeleton);
		AddPositionChannel(Schema, ChildBone, 1.f);
		FinalizeSchema(Schema);
		ASSERT_THAT(IsNull(Schema->GetMirrorDataTable(UE::PoseSearch::DefaultRole)));

		UPoseSearchDatabase* Database = MakeDatabase(Schema, { Loop });
		{ FPoseSearchDatabaseAnimationAsset Entry = *Database->GetDatabaseAnimationAsset(0); Entry.MirrorOption = EPoseSearchMirrorOption::MirroredOnly; Database->SetAnimationAssetAt(Entry, 0); }

		TestRunner->AddExpectedErrorPlain(TEXT("schema requires MirrorDataTable(s) to sample mirrored animation assets"), EAutomationExpectedErrorFlags::Contains, 1);
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Failed), int32(BuildIndex(Database))));
	}

	// CovID: G3-144 - Databases searched together with different schema default roles log an error
	TEST_METHOD(DatabasesWithDifferentDefaultRoles_LogInconsistentRole)
	{
		using namespace UE::UAF::Coverage::PoseSearch;

		UPoseSearchSchema* DefaultSchema = NewObject<UPoseSearchSchema>(GetTransientPackage());
		DefaultSchema->AddSkeleton(Skeleton, nullptr, UE::PoseSearch::DefaultRole);
		UPoseSearchSchema* IdleSchema = NewObject<UPoseSearchSchema>(GetTransientPackage());
		IdleSchema->AddSkeleton(Skeleton, nullptr, FName(TEXT("Idle")));
		UPoseSearchDatabase* DefaultDatabase = MakeDatabase(DefaultSchema, {});
		UPoseSearchDatabase* IdleDatabase = MakeDatabase(IdleSchema, {});

		TestRunner->AddExpectedErrorPlain(TEXT("GetCommonDefaultRole - inconsistent Role between provided Databases!"), EAutomationExpectedErrorFlags::Contains, 1);
		const TArray<TObjectPtr<const UPoseSearchDatabase>> Databases = { DefaultDatabase, IdleDatabase };
		const UE::PoseSearch::FRole Role = UE::PoseSearch::GetCommonDefaultRole(Databases);
		// The first database's role is used and the search can continue
		ASSERT_THAT(IsTrue(Role == UE::PoseSearch::DefaultRole));

		// Consistent roles stay silent
		const TArray<TObjectPtr<const UPoseSearchDatabase>> SameRole = { DefaultDatabase, DefaultDatabase };
		ASSERT_THAT(IsTrue(UE::PoseSearch::GetCommonDefaultRole(SameRole) == UE::PoseSearch::DefaultRole));
	}

	// CovID: G3-144 - Searching databases with different schema default roles logs an error, skips the database whose role the
	// search context does not provide and still returns a result from the first database (UE-406461)
	TEST_METHOD(MixedSchemaRoles_LogErrorAndSearchContinues)
	{
		using namespace UE::UAF::Coverage::PoseSearch;
		using namespace UE::PoseSearch;

		const FRole IdleRole(TEXT("Idle"));

		UAnimSequence* DefaultLoop = MakeSequence(Skeleton, TEXT("Cov_RoleDefault"), 30, true, SwingOffset);
		UPoseSearchSchema* DefaultSchema = MakeSchema(Skeleton);
		AddPositionChannel(DefaultSchema, ChildBone, 1.f);
		FinalizeSchema(DefaultSchema);
		UPoseSearchDatabase* DefaultDatabase = MakeDatabase(DefaultSchema, { DefaultLoop });
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(DefaultDatabase))));

		// A plain sequence always reports the default role, so a schema on another role only indexes multi-role assets
		UAnimSequence* IdleLoop = MakeSequence(Skeleton, TEXT("Cov_RoleIdle"), 30, true, SwingOffset);
		UPoseSearchInteractionAsset* IdleInteraction = NewObject<UPoseSearchInteractionAsset>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UPoseSearchInteractionAsset::StaticClass(), TEXT("PSIA_Cov_Idle")));
		FPoseSearchInteractionAssetItem& IdleItem = IdleInteraction->Items.AddDefaulted_GetRef();
		IdleItem.Animation = IdleLoop;
		IdleItem.Role = IdleRole;
		UPoseSearchSchema* IdleSchema = NewObject<UPoseSearchSchema>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UPoseSearchSchema::StaticClass(), TEXT("PSS_Cov_Idle")));
		IdleSchema->AddSkeleton(Skeleton, nullptr, IdleRole);
		UPoseSearchFeatureChannel_Position* IdlePosition = AddPositionChannel(IdleSchema, ChildBone, 1.f);
		IdlePosition->SampleRole = IdleRole;
		IdlePosition->OriginRole = IdleRole;
		FinalizeSchema(IdleSchema);
		UPoseSearchDatabase* IdleDatabase = MakeDatabase(IdleSchema, { IdleInteraction });
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(IdleDatabase))));

		// Same setup as the Motion Matching nodes: one role for the whole search, taken from the first database
		const TArray<TObjectPtr<const UPoseSearchDatabase>> Databases = { DefaultDatabase, IdleDatabase };
#if WITH_EDITOR && ENABLE_ANIM_DEBUG
		TestRunner->AddExpectedErrorPlain(TEXT("GetCommonDefaultRole - inconsistent Role between provided Databases!"), EAutomationExpectedErrorFlags::Contains, 1);
#endif
		const FRole CommonRole = GetCommonDefaultRole(Databases);
		ASSERT_THAT(IsTrue(CommonRole == DefaultRole));

		FPoseHistory PoseHistory;
		PoseHistory.Initialize_AnyThread(2, 1.f / 30.f);
		FChooserEvaluationContext ChooserContext(Skeleton);
		// FSearchContext allocates its queries from the thread's FMemStack, which the anim nodes mark per update
		FMemMark MemMark(FMemStack::Get());
		FSearchContext SearchContext(0.f, FFloatInterval(0.f, 0.f), FPoseSearchEvent());
		SearchContext.AddRole(CommonRole, &ChooserContext, &PoseHistory);

		// The same check also keeps the trace recording of a throttled frame from building a query for the skipped database
		FRole UnregisteredRole;
		ASSERT_THAT(IsTrue(SearchContext.AreSchemaRolesRegistered(DefaultSchema)));
		ASSERT_THAT(IsFalse(SearchContext.AreSchemaRolesRegistered(IdleSchema, &UnregisteredRole)));
		ASSERT_THAT(IsTrue(UnregisteredRole == IdleRole));

		TestRunner->AddExpectedErrorPlain(TEXT("is not provided by the search context"), EAutomationExpectedErrorFlags::Contains, 1);
		TArray<const UObject*> AssetsToSearch = { DefaultDatabase, IdleDatabase };
		FSearchResults_Single SearchResults;
		UPoseSearchLibrary::MotionMatch(SearchContext, AssetsToSearch, FPoseSearchContinuingProperties(), SearchResults);

		const FSearchResult& Best = SearchResults.GetBestResult();
		ASSERT_THAT(IsTrue(Best.PoseIdx != INDEX_NONE));
		ASSERT_THAT(IsTrue(Best.Database.Get() == DefaultDatabase));
	}

	// CovID: G3-161 - Schema used only at index build: editing it changes every referencing database's DDC key and index
	TEST_METHOD(SchemaEdit_ChangesKeyAndRebuildsEveryReferencingDatabase)
	{
		using namespace UE::UAF::Coverage::PoseSearch;

		UAnimSequence* SeqA = MakeSequence(Skeleton, TEXT("Cov_SchemaA"), 30, true, SwingOffset);
		UAnimSequence* SeqB = MakeSequence(Skeleton, TEXT("Cov_SchemaB"), 30, true, [](float T) { return FVector(0.0, 5.0 * T, 0.0); });
		UPoseSearchSchema* Schema = MakeSchema(Skeleton);
		AddPositionChannel(Schema, ChildBone, 1.f);
		FinalizeSchema(Schema);
		const int32 CardinalityBefore = Schema->SchemaCardinality;

		UPoseSearchDatabase* DatabaseA = MakeDatabase(Schema, { SeqA });
		UPoseSearchDatabase* DatabaseB = MakeDatabase(Schema, { SeqB });
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(DatabaseA))));
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(DatabaseB))));
		ASSERT_THAT(AreEqual(CardinalityBefore, DatabaseA->GetSearchIndex().WeightsSqrt.Num()));
		ASSERT_THAT(AreEqual(CardinalityBefore, DatabaseB->GetSearchIndex().WeightsSqrt.Num()));

		const FIoHash KeyABefore = UE::PoseSearch::FKeyBuilder(DatabaseA, true, false).Finalize();
		const FIoHash KeyBBefore = UE::PoseSearch::FKeyBuilder(DatabaseB, true, false).Finalize();

		// Edit the shared schema: add a velocity channel
		Schema->Modify();
		UPoseSearchFeatureChannel_Velocity* Velocity = NewObject<UPoseSearchFeatureChannel_Velocity>(Schema);
		Velocity->Bone.BoneName = ChildBone;
		Schema->AddChannel(Velocity);
		FinalizeSchema(Schema);
		ASSERT_THAT(IsTrue(Schema->SchemaCardinality > CardinalityBefore));

		ASSERT_THAT(IsTrue(UE::PoseSearch::FKeyBuilder(DatabaseA, true, false).Finalize() != KeyABefore));
		ASSERT_THAT(IsTrue(UE::PoseSearch::FKeyBuilder(DatabaseB, true, false).Finalize() != KeyBBefore));

		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(DatabaseA))));
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(DatabaseB))));
		ASSERT_THAT(AreEqual(Schema->SchemaCardinality, DatabaseA->GetSearchIndex().WeightsSqrt.Num()));
		ASSERT_THAT(AreEqual(Schema->SchemaCardinality, DatabaseB->GetSearchIndex().WeightsSqrt.Num()));
	}

	// CovID: G3-163 - Normalization Set two-way bookkeeping: a database pointing at a set it is not listed in
	// gets different normalization statistics from the set members (only listed databases share stats)
	TEST_METHOD(NormalizationSet_OnlyListedDatabasesShareStatistics)
	{
		using namespace UE::UAF::Coverage::PoseSearch;

		UAnimSequence* SmallSwing = MakeSequence(Skeleton, TEXT("Cov_NormSmall"), 30, true, [](float T) { return FVector(2.0 * FMath::Sin(T * UE_TWO_PI), 0.0, 0.0); });
		UAnimSequence* BigSwing = MakeSequence(Skeleton, TEXT("Cov_NormBig"), 30, true, [](float T) { return FVector(40.0 * FMath::Sin(T * UE_TWO_PI), 0.0, 0.0); });
		UPoseSearchSchema* Schema = MakeSchema(Skeleton);
		AddPositionChannel(Schema, ChildBone, 1.f);
		FinalizeSchema(Schema);

		UPoseSearchDatabase* Listed = MakeDatabase(Schema, { SmallSwing });
		UPoseSearchDatabase* PointingOnly = MakeDatabase(Schema, { BigSwing });
		UPoseSearchNormalizationSet* Set = NewObject<UPoseSearchNormalizationSet>(GetTransientPackage());
		Set->Databases.Add(Listed);
		Listed->NormalizationSet = Set;
		PointingOnly->NormalizationSet = Set;

		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(Listed))));
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(PointingOnly))));
		const TArray<float> ListedDeviation(Listed->GetSearchIndex().DeviationEditorOnly);
		const TArray<float> PointingDeviation(PointingOnly->GetSearchIndex().DeviationEditorOnly);
		ASSERT_THAT(AreEqual(ListedDeviation.Num(), PointingDeviation.Num()));
		// One-way bookkeeping: the pointing database is normalized with the set, the set member is not normalized with it
		bool bAnyDifferent = false;
		for (int32 Dim = 0; Dim < ListedDeviation.Num(); ++Dim)
		{
			bAnyDifferent |= !FMath::IsNearlyEqual(ListedDeviation[Dim], PointingDeviation[Dim], 1e-3f);
		}
		ASSERT_THAT(IsTrue(bAnyDifferent));

		// Two-way bookkeeping: once both are listed they share the same statistics
		const FIoHash ListedKeyBefore = UE::PoseSearch::FKeyBuilder(Listed, true, false).Finalize();
		Set->Modify();
		Set->Databases.Add(PointingOnly);
		Set->PostEditChange();
		const FIoHash ListedKeyAfter = UE::PoseSearch::FKeyBuilder(Listed, true, false).Finalize();
		ASSERT_THAT(IsTrue(ListedKeyBefore != ListedKeyAfter));
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(Listed))));
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(PointingOnly))));
		const auto& SharedA = Listed->GetSearchIndex().DeviationEditorOnly;
		const auto& SharedB = PointingOnly->GetSearchIndex().DeviationEditorOnly;
		ASSERT_THAT(AreEqual(SharedA.Num(), SharedB.Num()));
		for (int32 Dim = 0; Dim < SharedA.Num(); ++Dim)
		{
			ASSERT_THAT(IsNear(SharedA[Dim], SharedB[Dim], 1e-3f));
		}
	}

	// CovID: G3-157 - Pose Search Mode: KD-tree builds PCA data; VP Tree / Event Only are flagged experimental
	TEST_METHOD(PoseSearchModes_KDTreeBuildsPCAData_ExperimentalModesAreFlagged)
	{
		using namespace UE::UAF::Coverage::PoseSearch;

		const UEnum* ModeEnum = StaticEnum<EPoseSearchMode>();
		ASSERT_THAT(IsNotNull(ModeEnum));
		ASSERT_THAT(IsTrue(ModeEnum->GetDisplayNameTextByValue(int64(EPoseSearchMode::VPTree)).ToString().Contains(TEXT("Experimental"))));
		ASSERT_THAT(IsTrue(ModeEnum->GetDisplayNameTextByValue(int64(EPoseSearchMode::EventOnly)).ToString().Contains(TEXT("Experimental"))));
		ASSERT_THAT(IsFalse(ModeEnum->GetDisplayNameTextByValue(int64(EPoseSearchMode::PCAKDTree)).ToString().Contains(TEXT("Experimental"))));

		UAnimSequence* Loop = MakeSequence(Skeleton, TEXT("Cov_Modes"), 30, true, SwingOffset);
		UPoseSearchSchema* Schema = MakeSchema(Skeleton);
		AddPositionChannel(Schema, ChildBone, 1.f);
		FinalizeSchema(Schema);
		UPoseSearchDatabase* BruteForce = MakeDatabase(Schema, { Loop }, EPoseSearchMode::BruteForce);
		UPoseSearchDatabase* KDTree = MakeDatabase(Schema, { Loop }, EPoseSearchMode::PCAKDTree);
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(BruteForce))));
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(KDTree))));

		ASSERT_THAT(IsTrue(BruteForce->GetSearchIndex().PCAValues.IsEmpty()));
		ASSERT_THAT(IsFalse(KDTree->GetSearchIndex().PCAValues.IsEmpty()));
		// Same feature data either way
		ASSERT_THAT(AreEqual(BruteForce->GetSearchIndex().GetNumPoses(), KDTree->GetSearchIndex().GetNumPoses()));
		ASSERT_THAT(IsTrue(BruteForce->GetSearchIndex().Values == KDTree->GetSearchIndex().Values));
	}

	// CovID: G3-145 - Picking a Pose Search Database for an anim node slot creates a Motion Matching node with it
	TEST_METHOD(DatabaseAsset_CreatesMotionMatchingNodeDesc)
	{
		using namespace UE::UAF::Coverage::PoseSearch;

		UPoseSearchSchema* Schema = MakeSchema(Skeleton);
		UPoseSearchDatabase* Database = MakeDatabase(Schema, {});

		ASSERT_THAT(IsTrue(UE::UAF::FUAFAnimNodeDataFactory::IsAssetRegistered(UPoseSearchDatabase::StaticClass())));
		TInstancedStruct<UE::UAF::FUAFAnimNodeDesc> Desc = UE::UAF::FUAFAnimNodeDataFactory::CreateUAFAnimNodeDescFromObjectForSlot(Database, TInstancedStruct<UE::UAF::FUAFAnimNodeDesc>(), true);
		ASSERT_THAT(IsTrue(Desc.IsValid()));
		ASSERT_THAT(IsTrue(Desc.GetScriptStruct() == FindStruct(TEXT("/Script/UAFPoseSearch.MotionMatchingNodeDesc"))));

		const UE::UAF::FMotionMatchingNodeDesc& MotionMatching = static_cast<const UE::UAF::FMotionMatchingNodeDesc&>(Desc.Get());
		const TArray<TObjectPtr<UObject>>* Databases = static_cast<const TArray<TObjectPtr<UObject>>*>(MotionMatching.Databases.GetConstantValueMemory());
		ASSERT_THAT(IsNotNull(Databases));
		ASSERT_THAT(AreEqual(1, Databases->Num()));
		ASSERT_THAT(IsTrue((*Databases)[0] == Database));
		ASSERT_THAT(IsFalse(MotionMatching.Databases.HasBinding()));
	}
	// CovID: G3-147 - Original and Mirrored database: mirrored poses are indexed (and selectable); the plugin pulls UAF Mirroring
	TEST_METHOD(OriginalAndMirrored_IndexesMirroredPoses)
	{
		using namespace UE::UAF::Coverage::PoseSearch;

		// UAFPoseSearch depends on UAFMirroring (mirrored results play through the UAF mirror node)
		TSharedPtr<IPlugin> Plugin = IPluginManager::Get().FindPlugin(TEXT("UAFPoseSearch"));
		ASSERT_THAT(IsTrue(Plugin.IsValid()));
		bool bPullsMirroring = false;
		for (const FPluginReferenceDescriptor& Reference : Plugin->GetDescriptor().Plugins)
		{
			bPullsMirroring |= Reference.Name == TEXT("UAFMirroring") && Reference.bEnabled;
		}
		ASSERT_THAT(IsTrue(bPullsMirroring));

		// A mirror table for the cube: every bone mirrors onto itself across X
		UClass* MirrorClass = FindObject<UClass>(nullptr, TEXT("/Script/Engine.MirrorDataTable"));
		const UScriptStruct* RowStruct = FindStruct(TEXT("/Script/Engine.MirrorTableRow"));
		ASSERT_THAT(IsNotNull(MirrorClass));
		ASSERT_THAT(IsNotNull(RowStruct));
		UMirrorDataTable* Mirror = static_cast<UMirrorDataTable*>(NewObject<UDataTable>(GetTransientPackage(), MirrorClass));
		Mirror->RowStruct = const_cast<UScriptStruct*>(RowStruct);
		Mirror->Skeleton = Skeleton;
		Mirror->MirrorAxis = EAxis::X;
		const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
		for (int32 Bone = 0; Bone < RefSkeleton.GetNum(); ++Bone)
		{
			FInstancedStruct Row;
			Row.InitializeAs(RowStruct);
			FMirrorTableRow& MirrorRow = *reinterpret_cast<FMirrorTableRow*>(Row.GetMutableMemory());
			MirrorRow.Name = RefSkeleton.GetBoneName(Bone);
			MirrorRow.MirroredName = RefSkeleton.GetBoneName(Bone);
			MirrorRow.MirrorEntryType = EMirrorRowType::Bone;
			Mirror->AddRow(RefSkeleton.GetBoneName(Bone), Row.GetMemory(), RowStruct);
		}
		Mirror->PostEditChange();

		UAnimSequence* Loop = MakeSequence(Skeleton, TEXT("Cov_MirrorSrc"), 30, true, [](float T) { return FVector(10.0 + 5.0 * T, 0.0, 0.0); });
		UPoseSearchSchema* Schema = NewObject<UPoseSearchSchema>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UPoseSearchSchema::StaticClass(), TEXT("PSS_Cov_Mirror")));
		Schema->AddSkeleton(Skeleton, Mirror);
		AddPositionChannel(Schema, ChildBone, 1.f);
		FinalizeSchema(Schema);
		ASSERT_THAT(IsTrue(Schema->GetMirrorDataTable(UE::PoseSearch::DefaultRole) == Mirror));

		UPoseSearchDatabase* Database = MakeDatabase(Schema, { Loop });
		{ FPoseSearchDatabaseAnimationAsset Entry = *Database->GetDatabaseAnimationAsset(0); Entry.MirrorOption = EPoseSearchMirrorOption::UnmirroredAndMirrored; Database->SetAnimationAssetAt(Entry, 0); }
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(Database))));

		const FSearchIndex& Index = Database->GetSearchIndex();
		const FSearchIndexAsset* Original = nullptr;
		const FSearchIndexAsset* Mirrored = nullptr;
		for (const FSearchIndexAsset& Asset : Index.Assets)
		{
			(Asset.IsMirrored() ? Mirrored : Original) = &Asset;
		}
		ASSERT_THAT(IsNotNull(Original));
		ASSERT_THAT(IsNotNull(Mirrored));
		CA_ASSUME(Original != nullptr && Mirrored != nullptr);
		ASSERT_THAT(AreEqual(Original->GetNumPoses(), Mirrored->GetNumPoses()));
		ASSERT_THAT(AreEqual(2 * Original->GetNumPoses(), Index.GetNumPoses()));

		// The mirrored pose is the original reflected across X; brute force keeps the raw values (no PCA)
		TArray<float> Buffer;
		const TConstArrayView<float> OriginalValues = Index.GetPoseValuesSafe(Original->GetFirstPoseIdx(), Buffer);
		const TArray<float> OriginalCopy(OriginalValues);
		TArray<float> MirroredBuffer;
		const TConstArrayView<float> MirroredValues = Index.GetPoseValuesSafe(Mirrored->GetFirstPoseIdx(), MirroredBuffer);
		ASSERT_THAT(AreEqual(OriginalCopy.Num(), MirroredValues.Num()));
		// The mirrored copy is sampled through the mirror table, so its feature values are not the original's
		bool bAnyDifferent = false;
		for (int32 Dim = 0; Dim < OriginalCopy.Num(); ++Dim)
		{
			bAnyDifferent |= !FMath::IsNearlyEqual(OriginalCopy[Dim], MirroredValues[Dim], 1e-2f);
		}
		ASSERT_THAT(IsTrue(bAnyDifferent));
	}
};

TEST_CLASS(FUAFPoseSearchMotionMatchingTests, "Animation.UAF.Coverage.PoseSearch.MotionMatching")
{
	USkeletalMesh* Mesh = nullptr;
	USkeleton* Skeleton = nullptr;
	FName ChildBone;

	BEFORE_EACH()
	{
		using namespace UE::UAF::Coverage::PoseSearchHarness;
		Mesh = LoadCubeMesh();
		ASSERT_THAT(IsNotNull(Mesh));
		Skeleton = Mesh->GetSkeleton();
		ASSERT_THAT(IsNotNull(Skeleton));
		ChildBone = ChildBoneName(Skeleton);
		ASSERT_THAT(IsTrue(ChildBone != NAME_None));
	}

	AFTER_EACH()
	{
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
	}

	// CovID: G3-162 - A schema with future trajectory samples searched through a pose history without a trajectory still returns
	// a pose, and the search says why its quality will suffer (UE-406463)
	TEST_METHOD(FutureTrajectorySamples_WithoutTrajectory_SearchStillRuns)
	{
		using namespace UE::UAF::Coverage::PoseSearch;
		using namespace UE::PoseSearch;

		UAnimSequence* Loop = MakeSequence(Skeleton, TEXT("Cov_FutureTrajectory"), 30, true, SwingOffset);
		UPoseSearchSchema* Schema = MakeSchema(Skeleton);
		UPoseSearchFeatureChannel_Trajectory* Trajectory = NewObject<UPoseSearchFeatureChannel_Trajectory>(Schema);
		// The channel constructs with a default sample set (-0.4, 0, 0.35, 0.7 s); keep only the two future samples under test
		Trajectory->Samples.Reset();
		for (float Offset : { 0.5f, 1.f })
		{
			FPoseSearchTrajectorySample& Future = Trajectory->Samples.AddDefaulted_GetRef();
			Future.Offset = Offset;
			Future.Flags = int32(EPoseSearchTrajectoryFlags::Position);
		}
		Schema->AddChannel(Trajectory);
		AddPositionChannel(Schema, ChildBone, 1.f);
		FinalizeSchema(Schema);
		UPoseSearchDatabase* Database = MakeDatabase(Schema, { Loop });
		ASSERT_THAT(AreEqual(int32(EAsyncBuildIndexResult::Success), int32(BuildIndex(Database))));

		FPoseHistory PoseHistory;
		PoseHistory.Initialize_AnyThread(2, 1.f / 30.f);
		FChooserEvaluationContext ChooserContext(Skeleton);
		TArray<const UObject*> AssetsToSearch = { Database };

		auto RunSearch = [&PoseHistory, &ChooserContext, &AssetsToSearch]() -> int32
		{
			// FSearchContext allocates its queries from the thread's FMemStack, which the anim nodes mark per update
			FMemMark MemMark(FMemStack::Get());
			FSearchContext SearchContext(0.f, FFloatInterval(0.f, 0.f), FPoseSearchEvent());
			SearchContext.AddRole(DefaultRole, &ChooserContext, &PoseHistory);
			FSearchResults_Single SearchResults;
			UPoseSearchLibrary::MotionMatch(SearchContext, AssetsToSearch, FPoseSearchContinuingProperties(), SearchResults);
			return SearchResults.GetBestResult().PoseIdx;
		};

		// Two future samples, one report: the warning is per role per search, not per sample
		TestRunner->AddExpectedMessagePlain(TEXT("but the input IPoseHistory has no trajectory"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		ASSERT_THAT(IsTrue(RunSearch() != INDEX_NONE));

		// With a trajectory the same search stays quiet: the expected count above is exact
		FTransformTrajectory TransformTrajectory;
		for (float Time : { -0.5f, 0.f, 1.f })
		{
			FTransformTrajectorySample& Sample = TransformTrajectory.Samples.AddDefaulted_GetRef();
			Sample.TimeInSeconds = Time;
			Sample.Position = FVector(Time * 100.0, 0.0, 0.0);
		}
		PoseHistory.SetTrajectory(TransformTrajectory);
		ASSERT_THAT(IsTrue(RunSearch() != INDEX_NONE));
	}
};

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
