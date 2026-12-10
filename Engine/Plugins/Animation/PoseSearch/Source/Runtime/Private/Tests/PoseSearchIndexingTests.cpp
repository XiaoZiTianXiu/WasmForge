// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Animation/AnimData/IAnimationDataController.h"
#include "Animation/AnimNotifies/AnimNotifyState_DisableRootMotion.h"
#include "Animation/AnimNotifyQueue.h"
#include "Animation/AnimSequence.h"
#include "Animation/AnimTypes.h"
#include "Animation/PoseAsset.h"
#include "Animation/Skeleton.h"
#include "Chooser.h"
#include "Containers/Array.h"
#include "Containers/ArrayView.h"
#include "Containers/UnrealString.h"
#include "Engine/SkeletalMesh.h"
#include "HAL/CriticalSection.h"
#include "HAL/PlatformTime.h"
#include "IO/IoHash.h"
#include "Misc/FrameRate.h"
#include "Misc/OutputDevice.h"
#include "Misc/OutputDeviceRedirector.h"
#include "Misc/ScopeLock.h"
#include "ObjectChooser_Asset.h"
#include "ObjectTools.h"
#include "PoseSearch/Chooser/PoseSearchChooserColumn.h"
#include "PoseSearch/Chooser/PoseSearchChooserColumnMapping.h"
#include "PoseSearch/PoseSearchAnimNotifies.h"
#include "PoseSearch/PoseSearchAssetSampler.h"
#include "PoseSearch/PoseSearchDatabase.h"
#include "PoseSearch/PoseSearchDefines.h"
#include "PoseSearch/PoseSearchIndex.h"
#include "PoseSearch/PoseSearchDerivedData.h"
#include "PoseSearch/PoseSearchDerivedDataKey.h"
#include "PoseSearch/PoseSearchFeatureChannel_Position.h"
#include "PoseSearch/PoseSearchSchema.h"
#include "ReferenceSkeleton.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"
#include "UObject/UObjectGlobals.h"

#define LOCTEXT_NAMESPACE "PoseSearchIndexingTests"

namespace UE::PoseSearch::Private
{
	static const TCHAR* LexToString(EAsyncBuildIndexResult Result)
	{
		switch (Result)
		{
		case EAsyncBuildIndexResult::InProgress: return TEXT("InProgress");
		case EAsyncBuildIndexResult::Success: return TEXT("Success");
		case EAsyncBuildIndexResult::Failed: return TEXT("Failed");
		}
		return TEXT("Unknown");
	}

	// Records the LogPoseSearch lines, the only trace FAsyncPoseSearchDatabasesManagement leaves of its task state transitions
	// (PreCancelled, Cancelled, Removed, BeginCache...). DDC completions log from worker threads.
	class FPoseSearchLogCapture final : public FOutputDevice
	{
	public:
		FPoseSearchLogCapture()
		{
			GLog->AddOutputDevice(this);
		}

		virtual ~FPoseSearchLogCapture() override
		{
			GLog->RemoveOutputDevice(this);
		}

		virtual void Serialize(const TCHAR* Message, ELogVerbosity::Type Verbosity, const FName& Category) override
		{
			if (Category == LogPoseSearch.GetCategoryName())
			{
				FScopeLock Lock(&Mutex);
				Lines.Emplace(Message);
			}
		}

		virtual bool CanBeUsedOnAnyThread() const override { return true; }
		virtual bool CanBeUsedOnMultipleThreads() const override { return true; }

		int32 CountPreCancelled(const UPoseSearchDatabase& Database, const UObject& Cause) const
		{
			return CountLinesContaining(Database.GetName() + TEXT(" PreCancelled because of ") + Cause.GetName());
		}

		int32 CountCancelled(const UPoseSearchDatabase& Database) const
		{
			return CountLinesContaining(Database.GetName() + TEXT(" Cancelled"));
		}

		int32 CountRemovedBecauseCancelled(const UPoseSearchDatabase& Database) const
		{
			return CountLinesContaining(Database.GetName() + TEXT(" Removed because is Cancelled"));
		}

		int32 CountBeginCache(const UPoseSearchDatabase& Database) const
		{
			return CountLinesContaining(Database.GetName() + TEXT(" BeginCache"));
		}

		int32 CountBuiltFromCache(const UPoseSearchDatabase& Database) const
		{
			return CountLinesContaining(Database.GetName() + TEXT(" BuildIndex From Cache"));
		}

	private:
		int32 CountLinesContaining(const FString& Substring) const
		{
			FScopeLock Lock(&Mutex);
			int32 Count = 0;
			for (const FString& Line : Lines)
			{
				if (Line.Contains(Substring))
				{
					++Count;
				}
			}
			return Count;
		}

		mutable FCriticalSection Mutex;
		TArray<FString> Lines;
	};

	// Content independent fixture: sequences, schemas and databases built in code on the engine SkeletalCube.
	// Objects are outered to the transient package but not RF_Transient, which the key builder would skip.
	// Every latent step of a test captures the fixture, so the raw pointers the steps also capture stay valid.
	struct FIndexingTestFixture
	{
		FPoseSearchLogCapture Log;
		TArray<TStrongObjectPtr<UObject>> Objects;
		USkeleton* Skeleton = nullptr;
		FName ChildBoneName;

		FIndexingTestFixture()
		{
			if (USkeletalMesh* CubeMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Engine/EngineMeshes/SkeletalCube.SkeletalCube")))
			{
				Skeleton = CubeMesh->GetSkeleton();
			}

			if (Skeleton)
			{
				Keep(Skeleton);
				const FReferenceSkeleton& RefSkeleton = Skeleton->GetReferenceSkeleton();
				ChildBoneName = RefSkeleton.GetNum() > 1 ? RefSkeleton.GetBoneName(1) : NAME_None;
			}
		}

		template<typename ObjectType>
		ObjectType* Keep(ObjectType* Object)
		{
			Objects.Emplace(Object);
			return Object;
		}

		// 30 fps looping sequence with the child bone swinging on X, so every pose is distinct
		UAnimSequence* MakeSequence(const TCHAR* BaseName, int32 NumFrames = 30)
		{
			UAnimSequence* Sequence = NewObject<UAnimSequence>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UAnimSequence::StaticClass(), FName(BaseName)));
			Sequence->SetSkeleton(Skeleton);

			const FTransform RefTransform = Skeleton->GetReferenceSkeleton().GetRefBonePose()[1];

			IAnimationDataController& Controller = Sequence->GetController();
			Controller.OpenBracket(LOCTEXT("InitSequence", "InitSequence"), false);
			Controller.InitializeModel();
			Controller.SetFrameRate(FFrameRate(30, 1), false);
			Controller.SetNumberOfFrames(NumFrames, false);
			Controller.AddBoneCurve(ChildBoneName, false);

			TArray<FVector3f> Positions;
			TArray<FQuat4f> Rotations;
			TArray<FVector3f> Scales;
			for (int32 Key = 0; Key <= NumFrames; ++Key)
			{
				const float Time = Key / 30.0f;
				Positions.Add(FVector3f(RefTransform.GetTranslation() + FVector(10.0 * FMath::Sin(Time * UE_TWO_PI), 0.0, 0.0)));
				Rotations.Add(FQuat4f(RefTransform.GetRotation()));
				Scales.Add(FVector3f(RefTransform.GetScale3D()));
			}
			Controller.SetBoneTrackKeys(ChildBoneName, Positions, Rotations, Scales, false);
			// Without NotifyPopulated a stale compression result can be cached under the same DDC key
			Controller.NotifyPopulated();
			Controller.CloseBracket(false);

			Sequence->bLoop = true;
			Sequence->CacheDerivedDataForCurrentPlatform();
			Sequence->WaitOnExistingCompression();
			return Keep(Sequence);
		}

		UPoseSearchFeatureChannel_Position* AddPositionChannel(UPoseSearchSchema& Schema, float SampleTimeOffset) const
		{
			UPoseSearchFeatureChannel_Position* Channel = NewObject<UPoseSearchFeatureChannel_Position>(&Schema);
			Channel->Bone.BoneName = ChildBoneName;
			Channel->Weight = 1.f;
			Channel->SampleTimeOffset = SampleTimeOffset;
			Schema.AddChannel(Channel);
			return Channel;
		}

		// PostEditChange is the public route to UPoseSearchSchema::Finalize
		UPoseSearchSchema* MakeSchema()
		{
			UPoseSearchSchema* Schema = NewObject<UPoseSearchSchema>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UPoseSearchSchema::StaticClass(), TEXT("PSS_IndexingTest")));
			Schema->SampleRate = 30;
			Schema->AddSkeleton(Skeleton);
			AddPositionChannel(*Schema, 0.f);
			Schema->PostEditChange();
			return Keep(Schema);
		}

		UPoseSearchDatabase* MakeDatabase(const UPoseSearchSchema* Schema, TConstArrayView<UAnimSequence*> Sequences)
		{
			UPoseSearchDatabase* Database = NewObject<UPoseSearchDatabase>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UPoseSearchDatabase::StaticClass(), TEXT("PSD_IndexingTest")));
			Database->Schema = Schema;
			// brute force keeps the VPTree duplicate pose warnings out of the index build
			Database->PoseSearchMode = EPoseSearchMode::BruteForce;
			for (UAnimSequence* Sequence : Sequences)
			{
				FPoseSearchDatabaseAnimationAsset Entry;
				Entry.AnimAsset = Sequence;
				Database->AddAnimationAsset(Entry);
			}
			return Keep(Database);
		}

		// Notify state spanning the whole sequence, created the way Persona's notify track does it
		template<typename NotifyStateType>
		NotifyStateType* AddNotifyState(UAnimSequence& Sequence) const
		{
			NotifyStateType* NotifyState = NewObject<NotifyStateType>(&Sequence, NAME_None, RF_Transactional);

			FAnimNotifyEvent& Event = Sequence.Notifies.AddDefaulted_GetRef();
			Event.NotifyName = NotifyStateType::StaticClass()->GetFName();
			Event.Guid = FGuid::NewGuid();
			Event.Link(&Sequence, 0.f);
			Event.NotifyStateClass = NotifyState;
			Event.SetDuration(Sequence.GetPlayLength());
			Event.EndLink.Link(&Sequence, Event.EndLink.GetTime());
			return NotifyState;
		}
	};

	static EAsyncBuildIndexResult BuildIndexAndWait(const UPoseSearchDatabase* Database)
	{
		return FAsyncPoseSearchDatabasesManagement::RequestAsyncBuildIndex(Database, ERequestAsyncBuildFlag::NewRequest | ERequestAsyncBuildFlag::WaitForCompletion);
	}

	static EAsyncBuildIndexResult ContinueRequest(const UPoseSearchDatabase* Database)
	{
		return FAsyncPoseSearchDatabasesManagement::RequestAsyncBuildIndex(Database, ERequestAsyncBuildFlag::ContinueRequest);
	}

	static FIoHash BuildKey(const UPoseSearchDatabase* Database)
	{
		return FKeyBuilder(Database, true, false).Finalize();
	}

	static bool IsKeyDependency(const UPoseSearchDatabase* Database, const UObject* Object)
	{
		FKeyBuilder KeyBuilder(Database, true, false);
		KeyBuilder.Finalize();
		return KeyBuilder.GetDependencies().Contains(Object);
	}

	// Polls Condition once per engine frame, so FAsyncPoseSearchDatabasesManagement::Tick runs in between, until it passes or the timeout fails the test
	class FWaitUntilLatentCommand final : public IAutomationLatentCommand
	{
	public:
		FWaitUntilLatentCommand(FAutomationTestBase& InTest, const TCHAR* InDescription, TFunction<bool()> InCondition, double InTimeoutSeconds)
			: Test(InTest)
			, Description(InDescription)
			, Condition(MoveTemp(InCondition))
			, TimeoutSeconds(InTimeoutSeconds)
		{
		}

		virtual bool Update() override
		{
			if (Condition())
			{
				return true;
			}

			const double Now = FPlatformTime::Seconds();
			if (StartTime < 0.0)
			{
				StartTime = Now;
			}
			else if (Now - StartTime > TimeoutSeconds)
			{
				Test.AddError(FString::Printf(TEXT("Timed out after %.0f seconds waiting until %s"), TimeoutSeconds, *Description));
				return true;
			}
			return false;
		}

	private:
		FAutomationTestBase& Test;
		FString Description;
		TFunction<bool()> Condition;
		double TimeoutSeconds;
		double StartTime = -1.0;
	};

	static void WaitUntil(FAutomationTestBase& Test, const TCHAR* Description, TFunction<bool()> Condition, double TimeoutSeconds = 60.0)
	{
		FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FWaitUntilLatentCommand>(Test, Description, MoveTemp(Condition), TimeoutSeconds));
	}

	// Edits run one frame after the fixtures are built: OnObjectModified is broadcast once per object per frame
	// (FCoreUObjectDelegates::ObjectsModifiedThisFrame) and building a sequence already calls Modify on it
	static void WaitFrames(int32 NumFrames)
	{
		TSharedRef<int32> Remaining = MakeShared<int32>(NumFrames);
		FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FFunctionLatentCommand>([Remaining]()
			{
				return --(*Remaining) < 0;
			}));
	}

	static void Then(TFunction<void()> Step)
	{
		FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<FFunctionLatentCommand>([Step = MoveTemp(Step)]()
			{
				Step();
				return true;
			}));
	}
} // namespace UE::PoseSearch::Private

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchIndexingSynchronousBuildTest, "Animation.PoseSearch.Indexing.SynchronousBuild.SucceedsAndKeepsTheIndexWhileTheKeyIsUnchanged", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchIndexingSynchronousBuildTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	TSharedRef<FIndexingTestFixture> Fixture = MakeShared<FIndexingTestFixture>();
	if (!TestNotNull(TEXT("SkeletalCube skeleton"), Fixture->Skeleton))
	{
		return false;
	}

	UAnimSequence* Sequence = Fixture->MakeSequence(TEXT("Seq_SyncBuild"));
	UPoseSearchSchema* Schema = Fixture->MakeSchema();
	UPoseSearchDatabase* Database = Fixture->MakeDatabase(Schema, { Sequence });

	TestEqual(TEXT("Synchronous build"), LexToString(BuildIndexAndWait(Database)), LexToString(EAsyncBuildIndexResult::Success));
	TestFalse(TEXT("Index is empty after a successful build"), Database->GetSearchIndex().IsEmpty());
	TestTrue(TEXT("Index has poses"), Database->GetSearchIndex().GetNumPoses() > 0);
	TestEqual(TEXT("Index cardinality matches the schema"), Database->GetSearchIndex().GetNumDimensions(), Schema->SchemaCardinality);
	TestEqual(TEXT("Continue request on a built database"), LexToString(ContinueRequest(Database)), LexToString(EAsyncBuildIndexResult::Success));
	TestEqual(TEXT("One request started"), Fixture->Log.CountBeginCache(*Database), 1);

	// a new request with an unchanged key is a no-op on the finished task
	TestEqual(TEXT("New request with the same key"), LexToString(BuildIndexAndWait(Database)), LexToString(EAsyncBuildIndexResult::Success));
	TestEqual(TEXT("No second request for the same key"), Fixture->Log.CountBeginCache(*Database), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchIndexingInvalidSchemaTest, "Animation.PoseSearch.Indexing.Failure.InvalidSchemaFailsUntilASchemaIsAssigned", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchIndexingInvalidSchemaTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	TSharedRef<FIndexingTestFixture> Fixture = MakeShared<FIndexingTestFixture>();
	if (!TestNotNull(TEXT("SkeletalCube skeleton"), Fixture->Skeleton))
	{
		return false;
	}

	UAnimSequence* Sequence = Fixture->MakeSequence(TEXT("Seq_NoSchema"));
	UPoseSearchDatabase* Database = Fixture->MakeDatabase(nullptr, { Sequence });

	AddExpectedError(TEXT("BuildIndex Failed because of invalid Schema"), EAutomationExpectedErrorFlags::Contains, 1);
	TestEqual(TEXT("Build without a schema"), LexToString(BuildIndexAndWait(Database)), LexToString(EAsyncBuildIndexResult::Failed));
	TestEqual(TEXT("Continue request on a failed task"), LexToString(ContinueRequest(Database)), LexToString(EAsyncBuildIndexResult::Failed));

	WaitFrames(1);
	Then([this, Fixture, Database]()
		{
			// assigning a schema through the editor pre/post pair invalidates the cached key, so the failed task is restarted
			Database->Modify();
			Database->Schema = Fixture->MakeSchema();
			Database->PostEditChange();
			TestEqual(TEXT("Rebuild after assigning a schema"), LexToString(BuildIndexAndWait(Database)), LexToString(EAsyncBuildIndexResult::Success));
			TestFalse(TEXT("Index is built after assigning a schema"), Database->GetSearchIndex().IsEmpty());
		});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchIndexingNoAnimationAssetsTest, "Animation.PoseSearch.Indexing.Failure.NoAnimationAssetsFails", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchIndexingNoAnimationAssetsTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	TSharedRef<FIndexingTestFixture> Fixture = MakeShared<FIndexingTestFixture>();
	if (!TestNotNull(TEXT("SkeletalCube skeleton"), Fixture->Skeleton))
	{
		return false;
	}

	UPoseSearchDatabase* Database = Fixture->MakeDatabase(Fixture->MakeSchema(), {});

	TestEqual(TEXT("Build without animation assets"), LexToString(BuildIndexAndWait(Database)), LexToString(EAsyncBuildIndexResult::Failed));
	TestEqual(TEXT("Continue request on a failed task"), LexToString(ContinueRequest(Database)), LexToString(EAsyncBuildIndexResult::Failed));

	WaitFrames(1);
	Then([this, Fixture, Database]()
		{
			// adding an asset through the editor pre/post pair invalidates the cached key, so the failed task is restarted
			FPoseSearchDatabaseAnimationAsset Entry;
			Entry.AnimAsset = Fixture->MakeSequence(TEXT("Seq_AddedLater"));
			Database->Modify();
			Database->AddAnimationAsset(Entry);
			Database->PostEditChange();
			TestEqual(TEXT("Rebuild after adding an asset"), LexToString(BuildIndexAndWait(Database)), LexToString(EAsyncBuildIndexResult::Success));
			TestTrue(TEXT("Index has poses after adding an asset"), Database->GetSearchIndex().GetNumPoses() > 0);
		});
	return true;
}

// UPoseAsset is a UAnimationAsset the sampler can't extract from: the asset picker used to offer it and indexing asserted on it (UE-411407)
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchIndexingUnsupportedAssetTest, "Animation.PoseSearch.Indexing.Failure.UnsupportedAnimationAssetFailsUntilDisabled", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchIndexingUnsupportedAssetTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	TSharedRef<FIndexingTestFixture> Fixture = MakeShared<FIndexingTestFixture>();
	if (!TestNotNull(TEXT("SkeletalCube skeleton"), Fixture->Skeleton))
	{
		return false;
	}

	UPoseAsset* PoseAsset = Fixture->Keep(NewObject<UPoseAsset>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UPoseAsset::StaticClass(), TEXT("PA_Unsupported"))));
	PoseAsset->SetSkeleton(Fixture->Skeleton);

	TestFalse(TEXT("Sampler rejects UPoseAsset"), FAnimationAssetSampler::IsSupportedAnimationAsset(PoseAsset));
	TestFalse(TEXT("Asset picker filter rejects UPoseAsset"), FPoseSearchDatabaseAnimationAsset::IsAnimAssetClassSupported(UPoseAsset::StaticClass()));
	TestTrue(TEXT("Asset picker filter accepts UAnimSequence"), FPoseSearchDatabaseAnimationAsset::IsAnimAssetClassSupported(UAnimSequence::StaticClass()));

	AddExpectedError(TEXT("is not a supported animation asset"), EAutomationExpectedErrorFlags::Contains, 1);
	const FAnimationAssetSampler Sampler(PoseAsset);
	FAnimNotifyContext NotifyContext;
	Sampler.ExtractAnimNotifyContext(0.f, NotifyContext);
	TestTrue(TEXT("No notifies sampled from an unsupported asset"), NotifyContext.ActiveNotifies.IsEmpty());

	UPoseSearchDatabase* Database = Fixture->MakeDatabase(Fixture->MakeSchema(), { Fixture->MakeSequence(TEXT("Seq_Supported")) });
	FPoseSearchDatabaseAnimationAsset Entry;
	Entry.AnimAsset = PoseAsset;
	Database->AddAnimationAsset(Entry);
	TestFalse(TEXT("Database entry reports the unsupported asset"), Database->GetDatabaseAnimationAsset(1)->IsAnimationAssetSupported());
	TestTrue(TEXT("Database entry accepts the sequence"), Database->GetDatabaseAnimationAsset(0)->IsAnimationAssetSupported());

	AddExpectedError(TEXT("BuildIndex Failed because"), EAutomationExpectedErrorFlags::Contains, 1);
	TestEqual(TEXT("Build with an unsupported asset"), LexToString(BuildIndexAndWait(Database)), LexToString(EAsyncBuildIndexResult::Failed));

	WaitFrames(1);
	Then([this, Fixture, Database]()
		{
			// disabling the entry is the workaround the asset list warning points at, and it must not keep the build failing
			FPoseSearchDatabaseAnimationAsset DisabledEntry = *Database->GetDatabaseAnimationAsset(1);
			DisabledEntry.SetIsEnabled(false);
			Database->Modify();
			Database->SetAnimationAssetAt(DisabledEntry, 1);
			Database->PostEditChange();
			TestEqual(TEXT("Rebuild after disabling the unsupported asset"), LexToString(BuildIndexAndWait(Database)), LexToString(EAsyncBuildIndexResult::Success));
			TestTrue(TEXT("Index has poses from the supported asset"), Database->GetSearchIndex().GetNumPoses() > 0);
		});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchIndexingCompletionDelegateTest, "Animation.PoseSearch.Indexing.CompletionDelegate.BroadcastsOnceFromTick", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchIndexingCompletionDelegateTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	TSharedRef<FIndexingTestFixture> Fixture = MakeShared<FIndexingTestFixture>();
	if (!TestNotNull(TEXT("SkeletalCube skeleton"), Fixture->Skeleton))
	{
		return false;
	}

	UAnimSequence* Sequence = Fixture->MakeSequence(TEXT("Seq_Delegate"));
	UPoseSearchDatabase* Database = Fixture->MakeDatabase(Fixture->MakeSchema(), { Sequence });

	struct FCompletions
	{
		int32 NumSuccess = 0;
		int32 NumFailed = 0;
		FDelegateHandle Handle;
	};
	TSharedRef<FCompletions> Completions = MakeShared<FCompletions>();
	Completions->Handle = FAsyncPoseSearchDatabasesManagement::OnAsyncBuildIndexCompleted.AddLambda([Completions, Database](const UPoseSearchDatabase* CompletedDatabase, EAsyncBuildIndexResult Result)
		{
			if (CompletedDatabase == Database)
			{
				++(Result == EAsyncBuildIndexResult::Success ? Completions->NumSuccess : Completions->NumFailed);
			}
		});

	TestEqual(TEXT("Synchronous build"), LexToString(BuildIndexAndWait(Database)), LexToString(EAsyncBuildIndexResult::Success));

	// completion is reported from the manager Tick, outside its mutex, not from inside the request
	WaitUntil(*this, TEXT("the completion delegate reports the build"), [Completions]()
		{
			return Completions->NumSuccess > 0;
		});
	Then([this, Fixture, Completions, Database]()
		{
			TestEqual(TEXT("Success reported once"), Completions->NumSuccess, 1);
			TestEqual(TEXT("No failure reported"), Completions->NumFailed, 0);
			TestEqual(TEXT("Continue request after completion"), LexToString(ContinueRequest(Database)), LexToString(EAsyncBuildIndexResult::Success));
		});
	WaitFrames(2);
	Then([this, Fixture, Completions]()
		{
			TestEqual(TEXT("A continue request on a finished task does not re-broadcast"), Completions->NumSuccess, 1);
			FAsyncPoseSearchDatabasesManagement::OnAsyncBuildIndexCompleted.Remove(Completions->Handle);
		});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchIndexingSchemaEditTest, "Animation.PoseSearch.Indexing.DependencyEdit.PostNotificationCancelsAndRebuilds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchIndexingSchemaEditTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	TSharedRef<FIndexingTestFixture> Fixture = MakeShared<FIndexingTestFixture>();
	if (!TestNotNull(TEXT("SkeletalCube skeleton"), Fixture->Skeleton))
	{
		return false;
	}

	UAnimSequence* Sequence = Fixture->MakeSequence(TEXT("Seq_SchemaEdit"));
	UPoseSearchSchema* Schema = Fixture->MakeSchema();
	UPoseSearchDatabase* Database = Fixture->MakeDatabase(Schema, { Sequence });

	TestEqual(TEXT("Synchronous build"), LexToString(BuildIndexAndWait(Database)), LexToString(EAsyncBuildIndexResult::Success));
	const FIoHash KeyBefore = BuildKey(Database);
	const int32 CardinalityBefore = Schema->SchemaCardinality;

	WaitFrames(1);
	Then([this, Fixture, Database, Schema, KeyBefore, CardinalityBefore]()
		{
			// the editor pre/post pair on a key dependency: Modify puts the task on hold, the property changed broadcast releases it
			Schema->Modify();
			Fixture->AddPositionChannel(*Schema, 0.1f);
			Schema->PostEditChange();

			TestTrue(TEXT("Schema cardinality grew"), Schema->SchemaCardinality > CardinalityBefore);
			TestEqual(TEXT("Task put on hold by the schema Modify"), Fixture->Log.CountPreCancelled(*Database, *Schema), 1);
			TestEqual(TEXT("Hold released by the schema post notification"), Fixture->Log.CountCancelled(*Database), 1);
			TestEqual(TEXT("Continue request right after the edit"), LexToString(ContinueRequest(Database)), LexToString(EAsyncBuildIndexResult::InProgress));
			TestTrue(TEXT("Key changed"), BuildKey(Database) != KeyBefore);
		});
	WaitUntil(*this, TEXT("the database is reindexed after the schema edit"), [Database]()
		{
			return ContinueRequest(Database) == EAsyncBuildIndexResult::Success;
		});
	Then([this, Fixture, Database, Schema]()
		{
			TestEqual(TEXT("Cancelled task removed"), Fixture->Log.CountRemovedBecauseCancelled(*Database), 1);
			TestEqual(TEXT("A second request started"), Fixture->Log.CountBeginCache(*Database), 2);
			TestEqual(TEXT("Index cardinality follows the edited schema"), Database->GetSearchIndex().GetNumDimensions(), Schema->SchemaCardinality);
		});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchIndexingModifyWithoutPostTest, "Animation.PoseSearch.Indexing.DependencyEdit.ModifyWithoutPostNotificationIsReleasedByTick", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchIndexingModifyWithoutPostTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	TSharedRef<FIndexingTestFixture> Fixture = MakeShared<FIndexingTestFixture>();
	if (!TestNotNull(TEXT("SkeletalCube skeleton"), Fixture->Skeleton))
	{
		return false;
	}

	UAnimSequence* Sequence = Fixture->MakeSequence(TEXT("Seq_ModifyOnly"));
	UPoseSearchDatabase* Database = Fixture->MakeDatabase(Fixture->MakeSchema(), { Sequence });

	TestEqual(TEXT("Synchronous build"), LexToString(BuildIndexAndWait(Database)), LexToString(EAsyncBuildIndexResult::Success));
	const FIoHash KeyBefore = BuildKey(Database);
	const int32 NumPosesBefore = Database->GetSearchIndex().GetNumPoses();
	TestTrue(TEXT("The sequence is a key dependency"), IsKeyDependency(Database, Sequence));

	WaitFrames(1);
	Then([this, Fixture, Database, Sequence, KeyBefore]()
		{
			// Modify with no matching post notification: what UEditorAnimBaseObj::PreEditChange does to the sequence while one of its notifies is edited
			Sequence->Modify();

			TestEqual(TEXT("Task put on hold by the sequence Modify"), Fixture->Log.CountPreCancelled(*Database, *Sequence), 1);
			TestEqual(TEXT("Nothing released the hold"), Fixture->Log.CountCancelled(*Database), 0);
			TestEqual(TEXT("Continue request while on hold"), LexToString(ContinueRequest(Database)), LexToString(EAsyncBuildIndexResult::InProgress));
			TestTrue(TEXT("Key unchanged"), BuildKey(Database) == KeyBefore);
		});
	WaitUntil(*this, TEXT("the manager Tick releases the hold and the database is indexed again"), [Database]()
		{
			return ContinueRequest(Database) == EAsyncBuildIndexResult::Success;
		}, 30.0);
	Then([this, Fixture, Database, NumPosesBefore]()
		{
			TestEqual(TEXT("Hold released by Tick"), Fixture->Log.CountCancelled(*Database), 1);
			TestEqual(TEXT("Cancelled task removed"), Fixture->Log.CountRemovedBecauseCancelled(*Database), 1);
			TestEqual(TEXT("A second request started"), Fixture->Log.CountBeginCache(*Database), 2);
			TestTrue(TEXT("Second request is a DDC hit for the unchanged key"), Fixture->Log.CountBuiltFromCache(*Database) >= 1);
			TestEqual(TEXT("Same poses as before"), Database->GetSearchIndex().GetNumPoses(), NumPosesBefore);
		});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchIndexingExcludedNotifyEditTest, "Animation.PoseSearch.Indexing.NotifyEdit.NonPoseSearchNotifyStateKeepsTheKeyAndRecovers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchIndexingExcludedNotifyEditTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	TSharedRef<FIndexingTestFixture> Fixture = MakeShared<FIndexingTestFixture>();
	if (!TestNotNull(TEXT("SkeletalCube skeleton"), Fixture->Skeleton))
	{
		return false;
	}

	UAnimSequence* Sequence = Fixture->MakeSequence(TEXT("Seq_ExcludedNotify"));
	UAnimNotifyState_DisableRootMotion* NotifyState = Fixture->AddNotifyState<UAnimNotifyState_DisableRootMotion>(*Sequence);
	UPoseSearchDatabase* Database = Fixture->MakeDatabase(Fixture->MakeSchema(), { Sequence });

	TestEqual(TEXT("Synchronous build"), LexToString(BuildIndexAndWait(Database)), LexToString(EAsyncBuildIndexResult::Success));
	TestFalse(TEXT("Non PoseSearch notify states are not key dependencies"), IsKeyDependency(Database, NotifyState));
	const FIoHash KeyBefore = BuildKey(Database);

	WaitFrames(1);
	Then([this, Fixture, Database, Sequence, NotifyState, KeyBefore]()
		{
			// the Persona details panel edit: Modify on the owning sequence, then the property changed broadcast on the notify, which the key builder filters out
			Sequence->Modify();
			NotifyState->Modify();
			NotifyState->PostEditChange();

			TestEqual(TEXT("Task put on hold by the sequence Modify"), Fixture->Log.CountPreCancelled(*Database, *Sequence), 1);
			TestEqual(TEXT("The notify post notification does not release the hold"), Fixture->Log.CountCancelled(*Database), 0);
			TestEqual(TEXT("Continue request while on hold"), LexToString(ContinueRequest(Database)), LexToString(EAsyncBuildIndexResult::InProgress));
			TestTrue(TEXT("Key unchanged"), BuildKey(Database) == KeyBefore);
		});
	WaitUntil(*this, TEXT("the manager Tick releases the hold and the database is indexed again"), [Database]()
		{
			return ContinueRequest(Database) == EAsyncBuildIndexResult::Success;
		}, 30.0);
	Then([this, Fixture, Database]()
		{
			TestEqual(TEXT("Hold released by Tick"), Fixture->Log.CountCancelled(*Database), 1);
			TestEqual(TEXT("Cancelled task removed"), Fixture->Log.CountRemovedBecauseCancelled(*Database), 1);
			TestTrue(TEXT("Second request is a DDC hit for the unchanged key"), Fixture->Log.CountBuiltFromCache(*Database) >= 1);
		});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchIndexingPoseSearchNotifyEditTest, "Animation.PoseSearch.Indexing.NotifyEdit.PoseSearchNotifyStateChangesTheKeyAndRebuilds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchIndexingPoseSearchNotifyEditTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	TSharedRef<FIndexingTestFixture> Fixture = MakeShared<FIndexingTestFixture>();
	if (!TestNotNull(TEXT("SkeletalCube skeleton"), Fixture->Skeleton))
	{
		return false;
	}

	UAnimSequence* Sequence = Fixture->MakeSequence(TEXT("Seq_PoseSearchNotify"));
	UAnimNotifyState_PoseSearchModifyCost* NotifyState = Fixture->AddNotifyState<UAnimNotifyState_PoseSearchModifyCost>(*Sequence);
	UPoseSearchDatabase* Database = Fixture->MakeDatabase(Fixture->MakeSchema(), { Sequence });

	TestEqual(TEXT("Synchronous build"), LexToString(BuildIndexAndWait(Database)), LexToString(EAsyncBuildIndexResult::Success));
	TestTrue(TEXT("PoseSearch notify states are key dependencies"), IsKeyDependency(Database, NotifyState));
	const FIoHash KeyBefore = BuildKey(Database);

	WaitFrames(1);
	Then([this, Fixture, Database, Sequence, NotifyState, KeyBefore]()
		{
			// same edit as the excluded notify case, but this notify passes the key builder filter, so its post notification releases the hold at once
			Sequence->Modify();
			NotifyState->Modify();
			NotifyState->CostAddend = 5.f;
			NotifyState->PostEditChange();

			TestEqual(TEXT("Task put on hold by the sequence Modify"), Fixture->Log.CountPreCancelled(*Database, *Sequence), 1);
			TestEqual(TEXT("Task put on hold by the notify Modify"), Fixture->Log.CountPreCancelled(*Database, *NotifyState), 1);
			TestEqual(TEXT("Hold released by the notify post notification"), Fixture->Log.CountCancelled(*Database), 1);
			TestEqual(TEXT("Continue request right after the edit"), LexToString(ContinueRequest(Database)), LexToString(EAsyncBuildIndexResult::InProgress));
			TestTrue(TEXT("Key changed"), BuildKey(Database) != KeyBefore);
		});
	WaitUntil(*this, TEXT("the database is reindexed after the notify edit"), [Database]()
		{
			return ContinueRequest(Database) == EAsyncBuildIndexResult::Success;
		});
	Then([this, Fixture, Database]()
		{
			TestEqual(TEXT("Cancelled task removed"), Fixture->Log.CountRemovedBecauseCancelled(*Database), 1);
			TestEqual(TEXT("A second request started"), Fixture->Log.CountBeginCache(*Database), 2);
			TestFalse(TEXT("Index is built"), Database->GetSearchIndex().IsEmpty());
		});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchIndexingSharedDependencyTest, "Animation.PoseSearch.Indexing.SharedDependency.EverySharingDatabaseIsHeldAndRecovers", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchIndexingSharedDependencyTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	TSharedRef<FIndexingTestFixture> Fixture = MakeShared<FIndexingTestFixture>();
	if (!TestNotNull(TEXT("SkeletalCube skeleton"), Fixture->Skeleton))
	{
		return false;
	}

	UAnimSequence* Sequence = Fixture->MakeSequence(TEXT("Seq_Shared"));
	UPoseSearchSchema* Schema = Fixture->MakeSchema();
	UPoseSearchDatabase* DatabaseA = Fixture->MakeDatabase(Schema, { Sequence });
	UPoseSearchDatabase* DatabaseB = Fixture->MakeDatabase(Schema, { Sequence });

	TestEqual(TEXT("Synchronous build A"), LexToString(BuildIndexAndWait(DatabaseA)), LexToString(EAsyncBuildIndexResult::Success));
	TestEqual(TEXT("Synchronous build B"), LexToString(BuildIndexAndWait(DatabaseB)), LexToString(EAsyncBuildIndexResult::Success));

	WaitFrames(1);
	Then([this, Fixture, DatabaseA, DatabaseB, Sequence]()
		{
			Sequence->Modify();

			TestEqual(TEXT("A put on hold"), Fixture->Log.CountPreCancelled(*DatabaseA, *Sequence), 1);
			TestEqual(TEXT("B put on hold"), Fixture->Log.CountPreCancelled(*DatabaseB, *Sequence), 1);
			TestEqual(TEXT("Continue request A while on hold"), LexToString(ContinueRequest(DatabaseA)), LexToString(EAsyncBuildIndexResult::InProgress));
			TestEqual(TEXT("Continue request B while on hold"), LexToString(ContinueRequest(DatabaseB)), LexToString(EAsyncBuildIndexResult::InProgress));
		});
	WaitUntil(*this, TEXT("both databases sharing the sequence are indexed again"), [DatabaseA, DatabaseB]()
		{
			// both requests every poll, so neither task waits on the other to be re-requested
			const bool bSuccessA = ContinueRequest(DatabaseA) == EAsyncBuildIndexResult::Success;
			const bool bSuccessB = ContinueRequest(DatabaseB) == EAsyncBuildIndexResult::Success;
			return bSuccessA && bSuccessB;
		}, 30.0);
	Then([this, Fixture, DatabaseA, DatabaseB]()
		{
			TestEqual(TEXT("A cancelled task removed"), Fixture->Log.CountRemovedBecauseCancelled(*DatabaseA), 1);
			TestEqual(TEXT("B cancelled task removed"), Fixture->Log.CountRemovedBecauseCancelled(*DatabaseB), 1);
			TestFalse(TEXT("A index is built"), DatabaseA->GetSearchIndex().IsEmpty());
			TestFalse(TEXT("B index is built"), DatabaseB->GetSearchIndex().IsEmpty());
		});
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchIndexingInFlightEditTest, "Animation.PoseSearch.Indexing.InFlight.EditDuringAnAsynchronousRequestRebuildsWithTheFinalState", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchIndexingInFlightEditTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	TSharedRef<FIndexingTestFixture> Fixture = MakeShared<FIndexingTestFixture>();
	if (!TestNotNull(TEXT("SkeletalCube skeleton"), Fixture->Skeleton))
	{
		return false;
	}

	UAnimSequence* Sequence = Fixture->MakeSequence(TEXT("Seq_InFlight"));
	UPoseSearchSchema* Schema = Fixture->MakeSchema();
	UPoseSearchDatabase* Database = Fixture->MakeDatabase(Schema, { Sequence });

	TestEqual(TEXT("First asynchronous request"), LexToString(ContinueRequest(Database)), LexToString(EAsyncBuildIndexResult::InProgress));

	// edit a dependency while that request is still in flight
	Schema->Modify();
	Fixture->AddPositionChannel(*Schema, 0.1f);
	Schema->PostEditChange();

	WaitUntil(*this, TEXT("the database is indexed with the edited schema"), [Database]()
		{
			return ContinueRequest(Database) == EAsyncBuildIndexResult::Success;
		});
	Then([this, Fixture, Database, Schema]()
		{
			TestEqual(TEXT("Index cardinality follows the edited schema"), Database->GetSearchIndex().GetNumDimensions(), Schema->SchemaCardinality);
			TestEqual(TEXT("The in-flight request was cancelled and a new one started"), Fixture->Log.CountBeginCache(*Database), 2);
		});
	return true;
}

namespace UE::PoseSearch::Private
{
	PRAGMA_DISABLE_EXPERIMENTAL_WARNINGS

	// root chooser owning a database and pose search columns whose rows reference the sequences, the layout of a motion matching chooser in content
	struct FChooserDatabaseLayout
	{
		UChooserTable* RootChooser = nullptr;
		UPoseSearchDatabase* Database = nullptr;
		FPoseSearchColumn* Column = nullptr;
	};

	static FPoseSearchColumn& AddColumnReferencing(UChooserTable& Chooser, UPoseSearchDatabase& Database, TConstArrayView<UAnimSequence*> Sequences, bool bDisabled)
	{
		FInstancedStruct& ColumnData = Chooser.ColumnsStructs.AddDefaulted_GetRef();
		ColumnData.InitializeAs<FPoseSearchColumn>();
		FChooserColumnBase& ColumnBase = ColumnData.GetMutable<FChooserColumnBase>();
		ColumnBase.Initialize(&Chooser);
		ColumnBase.bDisabled = bDisabled;
		ColumnBase.SetNumRows(Sequences.Num());

		FPoseSearchColumn& Column = ColumnData.GetMutable<FPoseSearchColumn>();
		for (int32 RowIndex = 0; RowIndex < Sequences.Num(); ++RowIndex)
		{
			FPoseSearchColumnRow& Row = Column.EditRowValue(RowIndex);
			Row.Database = &Database;
			Row.Data.AnimAsset = Sequences[RowIndex];
		}
		return Column;
	}

	static FChooserDatabaseLayout MakeChooserDatabase(FIndexingTestFixture& Fixture, const UPoseSearchSchema* Schema, TConstArrayView<UAnimSequence*> Sequences, TConstArrayView<int32> DisabledRows, bool bWithDisabledColumn)
	{
		FChooserDatabaseLayout Layout;
		Layout.RootChooser = Fixture.Keep(NewObject<UChooserTable>(GetTransientPackage(), MakeUniqueObjectName(GetTransientPackage(), UChooserTable::StaticClass(), TEXT("CHT_IndexingTest")), RF_Transactional));
		Layout.Database = Fixture.Keep(NewObject<UPoseSearchDatabase>(Layout.RootChooser, MakeUniqueObjectName(Layout.RootChooser, UPoseSearchDatabase::StaticClass(), TEXT("PSD_IndexingTest")), RF_Transactional));
		Layout.Database->Schema = Schema;
		Layout.Database->PoseSearchMode = EPoseSearchMode::BruteForce;
		Layout.RootChooser->AddNestedObject(Layout.Database);

		// the row results reference the sequences too: the mapping checks the column data against them
		for (UAnimSequence* Sequence : Sequences)
		{
			FInstancedStruct& Result = Layout.RootChooser->ResultsStructs.AddDefaulted_GetRef();
			Result.InitializeAs<FAssetChooser>();
			Result.GetMutable<FAssetChooser>().Asset = Sequence;
		}
		Layout.RootChooser->DisabledRows.SetNumZeroed(Sequences.Num());
		for (int32 RowIndex : DisabledRows)
		{
			Layout.RootChooser->DisabledRows[RowIndex] = true;
		}

		Layout.Column = &AddColumnReferencing(*Layout.RootChooser, *Layout.Database, Sequences, false);
		if (bWithDisabledColumn)
		{
			AddColumnReferencing(*Layout.RootChooser, *Layout.Database, Sequences, true);
		}

		Layout.RootChooser->PostEditChange();
		return Layout;
	}

	// the animation each index entry resolves to through the database, the lookup IndexDatabase and the runtime search perform
	static TArray<const UObject*> ResolveEntries(const UPoseSearchDatabase& Database, TConstArrayView<FSearchIndexAsset> Entries)
	{
		TArray<const UObject*> Animations;
		for (const FSearchIndexAsset& Entry : Entries)
		{
			const FPoseSearchDatabaseAnimationAsset* DatabaseAsset = Database.GetDatabaseAnimationAsset(Entry.GetSourceAssetIdx());
			Animations.Add(DatabaseAsset ? DatabaseAsset->GetAnimationAsset() : nullptr);
		}
		return Animations;
	}

	PRAGMA_ENABLE_EXPERIMENTAL_WARNINGS
} // namespace UE::PoseSearch::Private

// the cooked index is built before UChooserTable::PreSave strips the disabled rows out of the chooser, so its entries have to keep resolving to the
// same animations through the mapping rebuilt from the stripped table, which is the mapping the cooked game builds on load
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchIndexingChooserStripRowsTest, "Animation.PoseSearch.Indexing.Chooser.IndexSurvivesCookStripOfDisabledRows", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchIndexingChooserStripRowsTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	TSharedRef<FIndexingTestFixture> Fixture = MakeShared<FIndexingTestFixture>();
	if (!TestNotNull(TEXT("SkeletalCube skeleton"), Fixture->Skeleton))
	{
		return false;
	}

	UAnimSequence* Sequences[] = { Fixture->MakeSequence(TEXT("Seq_Row0")), Fixture->MakeSequence(TEXT("Seq_Row1")), Fixture->MakeSequence(TEXT("Seq_Row2")), Fixture->MakeSequence(TEXT("Seq_Row3")) };
	const FChooserDatabaseLayout Layout = MakeChooserDatabase(*Fixture, Fixture->MakeSchema(), Sequences, { 1 }, false);
	TestEqual(TEXT("Entries skip the disabled row"), Layout.Database->GetNumAnimationAssets(), 3);

	if (!TestEqual(TEXT("Build"), LexToString(BuildIndexAndWait(Layout.Database)), LexToString(EAsyncBuildIndexResult::Success)))
	{
		return false;
	}

	const TArray<FSearchIndexAsset> CookedEntries(Layout.Database->GetSearchIndex().Assets);
	const TArray<const UObject*> ExpectedAnimations = { Sequences[0], Sequences[2], Sequences[3] };
	TestTrue(TEXT("Index entries resolve to the enabled rows before the strip"), ResolveEntries(*Layout.Database, CookedEntries) == ExpectedAnimations);

	// what cook PreSave does to the chooser, after the cooker has already waited for this index
	Layout.RootChooser->PopulateCookedData(true);
	TestEqual(TEXT("Rows after the strip"), Layout.RootChooser->ResultsStructs.Num(), 3);
	TestEqual(TEXT("Entries after the strip"), Layout.Database->GetNumAnimationAssets(), 3);
	TestTrue(TEXT("Index entries resolve to the same animations after the strip"), ResolveEntries(*Layout.Database, CookedEntries) == ExpectedAnimations);

	// the search result path: entry -> chooser row -> row data
	for (int32 EntryIndex = 0; EntryIndex < CookedEntries.Num(); ++EntryIndex)
	{
		const int32 RowIndex = Layout.Column->GetMapping().GetRowIndex(CookedEntries[EntryIndex].GetSourceAssetIdx(), Layout.Database);
		TestEqual(*FString::Printf(TEXT("Row data of entry %d after the strip"), EntryIndex), static_cast<const UObject*>(Layout.Column->GetRowValue(RowIndex).Data.AnimAsset.Get()), ExpectedAnimations[EntryIndex]);
	}
	return true;
}

// a disabled column is not evaluated and the cook strips it: its rows must not be database entries, or the index built before the strip is
// offset against the mapping of the cooked chooser
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchIndexingChooserStripColumnTest, "Animation.PoseSearch.Indexing.Chooser.IndexSurvivesCookStripOfDisabledColumn", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchIndexingChooserStripColumnTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	TSharedRef<FIndexingTestFixture> Fixture = MakeShared<FIndexingTestFixture>();
	if (!TestNotNull(TEXT("SkeletalCube skeleton"), Fixture->Skeleton))
	{
		return false;
	}

	UAnimSequence* Sequences[] = { Fixture->MakeSequence(TEXT("Seq_Row0")), Fixture->MakeSequence(TEXT("Seq_Row1")) };
	const FChooserDatabaseLayout Layout = MakeChooserDatabase(*Fixture, Fixture->MakeSchema(), Sequences, {}, true);
	TestEqual(TEXT("A disabled column contributes no entries"), Layout.Database->GetNumAnimationAssets(), 2);

	if (!TestEqual(TEXT("Build"), LexToString(BuildIndexAndWait(Layout.Database)), LexToString(EAsyncBuildIndexResult::Success)))
	{
		return false;
	}

	const TArray<FSearchIndexAsset> CookedEntries(Layout.Database->GetSearchIndex().Assets);
	const TArray<const UObject*> ExpectedAnimations = { Sequences[0], Sequences[1] };
	TestTrue(TEXT("Index entries resolve to the enabled column rows before the strip"), ResolveEntries(*Layout.Database, CookedEntries) == ExpectedAnimations);

	Layout.RootChooser->PopulateCookedData(true);
	TestEqual(TEXT("Columns after the strip"), Layout.RootChooser->ColumnsStructs.Num(), 1);
	TestEqual(TEXT("Entries after the strip"), Layout.Database->GetNumAnimationAssets(), 2);
	TestTrue(TEXT("Index entries resolve to the same animations after the strip"), ResolveEntries(*Layout.Database, CookedEntries) == ExpectedAnimations);
	return true;
}

// ObjectTools::ForceDeleteObjects refuses to delete an asset still referenced once the references to it are replaced, its subobjects included: an
// index task in flight keeps its database alive, so the pre delete has to cancel the task of every database nested in the chooser, not just one
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPoseSearchIndexingChooserForceDeleteTest, "Animation.PoseSearch.Indexing.Chooser.ForceDeleteCancelsEveryNestedDatabaseTask", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPoseSearchIndexingChooserForceDeleteTest::RunTest(const FString& Parameters)
{
	using namespace UE::PoseSearch;
	using namespace UE::PoseSearch::Private;

	TSharedRef<FIndexingTestFixture> Fixture = MakeShared<FIndexingTestFixture>();
	if (!TestNotNull(TEXT("SkeletalCube skeleton"), Fixture->Skeleton))
	{
		return false;
	}

	UAnimSequence* Sequences[] = { Fixture->MakeSequence(TEXT("Seq_Row0")), Fixture->MakeSequence(TEXT("Seq_Row1")) };
	const UPoseSearchSchema* Schema = Fixture->MakeSchema();

	// an asset in a package of its own, not kept by the fixture: a strong reference would count as a referencer of it
	UPackage* Package = CreatePackage(*FString::Printf(TEXT("/Temp/PoseSearchIndexingForceDelete_%s"), *FGuid::NewGuid().ToString()));
	UChooserTable* RootChooser = NewObject<UChooserTable>(Package, TEXT("CHT_ForceDelete"), RF_Public | RF_Standalone | RF_Transactional);
	for (UAnimSequence* Sequence : Sequences)
	{
		FInstancedStruct& Result = RootChooser->ResultsStructs.AddDefaulted_GetRef();
		Result.InitializeAs<FAssetChooser>();
		Result.GetMutable<FAssetChooser>().Asset = Sequence;
	}
	RootChooser->DisabledRows.SetNumZeroed(UE_ARRAY_COUNT(Sequences));

	TArray<TWeakObjectPtr<UPoseSearchDatabase>> WeakDatabases;
	for (const TCHAR* DatabaseName : { TEXT("PSD_A"), TEXT("PSD_B") })
	{
		UPoseSearchDatabase* Database = NewObject<UPoseSearchDatabase>(RootChooser, DatabaseName, RF_Transactional);
		Database->Schema = Schema;
		Database->PoseSearchMode = EPoseSearchMode::BruteForce;
		RootChooser->AddNestedObject(Database);
		AddColumnReferencing(*RootChooser, *Database, Sequences, false);
		WeakDatabases.Add(Database);
	}
	RootChooser->PostEditChange();

	// the state of a chooser that was just loaded: its database requests are in flight until Tick completes them
	for (const TWeakObjectPtr<UPoseSearchDatabase>& Database : WeakDatabases)
	{
		TestEqual(*FString::Printf(TEXT("Request of %s"), *Database->GetName()), LexToString(ContinueRequest(Database.Get())), LexToString(EAsyncBuildIndexResult::InProgress));
	}

	const TWeakObjectPtr<UChooserTable> WeakRootChooser = RootChooser;
	TArray<UObject*> ObjectsToDelete = { RootChooser };
	RootChooser = nullptr;
	TestEqual(TEXT("Deleted assets"), ObjectTools::ForceDeleteObjects(ObjectsToDelete, false), 1);
	TestFalse(TEXT("Root chooser after the delete"), WeakRootChooser.IsValid());
	for (const TWeakObjectPtr<UPoseSearchDatabase>& Database : WeakDatabases)
	{
		TestFalse(TEXT("Nested database after the delete"), Database.IsValid());
	}
	return true;
}

#undef LOCTEXT_NAMESPACE

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
