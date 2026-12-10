// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AnimNextTest.h"
#include "Animation/Skeleton.h"
#include "Async/Async.h"
#include "Components/SkeletalMeshComponent.h"
#include "UAFDataRegistry.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "Graph/UAFSystemOutputComponent.h"
#include "ISystemOutputAdapter.h"
#include "ReferencePose.h"
#include "ReferencePoseAutomationTestUtils.h"
#include "RemapPoseData.h"
#include "RemapPoseDataPool.h"
#include "SkeletalMeshTypes.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"

#include <atomic>

namespace UE::UAF::Tests
{
	// Gives the tests access to the private members of the output component.
	struct FUAFSystemOutputReferencePoseTests
	{
		static void BindSystemOutputAdapter(FUAFSystemOutputComponent& InComponent, ISystemOutputAdapter& InSystemOutputAdapter)
		{
			InComponent.BindSystemOutputAdapter(InSystemOutputAdapter);
		}

		static void UnbindSystemOutputAdapter(FUAFSystemOutputComponent& InComponent)
		{
			InComponent.UnbindSystemOutputAdapter();
		}

		static void BeginExecution(FUAFSystemOutputComponent& InComponent)
		{
			InComponent.OnBeginExecution(0.0f);
		}

		// Prepares the output pose for the current reference pose, as WriteOutput does for a reference pose write.
		static void PreparePose(FUAFSystemOutputComponent& InComponent)
		{
			const FReferencePose& ReferencePose = InComponent.RefPose.ReferencePose.GetRef<FReferencePose>();
			constexpr bool bSetRefPose = true;
			constexpr bool bAdditive = false;
			InComponent.Pose.LODPose.PrepareForLOD(ReferencePose, ReferencePose.GetSourceLODLevel(), bSetRefPose, bAdditive);
		}

		// Prepares the output pose, and advances the write serial number as WriteOutput does, so that readers see a new write.
		static void WritePose(FUAFSystemOutputComponent& InComponent)
		{
			PreparePose(InComponent);
			++InComponent.WriteSerialNumber;
		}

		static bool RefreshPoseCopy(const FUAFSystemOutputComponent& InComponent, uint32& InOutSerialNumber, FAnimNextGraphLODPose& InOutPose)
		{
			return InComponent.RefreshPoseCopy(InOutSerialNumber, InOutPose);
		}

		static const FReferencePose* GetPoseReferencePose(const FUAFSystemOutputComponent& InComponent)
		{
			return InComponent.Pose.LODPose.RefPose;
		}
	};
}

namespace UE::UAF::Tests::ReferencePoseUpdate
{
	using ReferencePoseTestUtils::AddRenderData;
	using ReferencePoseTestUtils::CreateSkeletalMesh;

	// Supplies a fixed mesh to an output component, and ignores the write signals.
	class FTestSystemOutputAdapter : public ISystemOutputAdapter
	{
	public:
		explicit FTestSystemOutputAdapter(USkeletalMesh* InSkeletalMesh)
			: SkeletalMesh(InSkeletalMesh)
		{
		}

	private:
		virtual FInputData GetInputData() const override
		{
			return FInputData(SkeletalMesh, 0);
		}

		virtual void SignalOutputWritten(const FModuleTaskContext& InContext) override
		{
		}

		virtual void SignalOutputFinalized(const FModuleTaskContext& InContext) override
		{
		}

		USkeletalMesh* SkeletalMesh = nullptr;
	};

	// Creates a transient skeleton with the given bones.
	static USkeleton* CreateSkeleton(TConstArrayView<FName> BoneNames, bool bParentToRoot = false)
	{
		USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage());
		Skeleton->MergeAllBonesToBoneTree(CreateSkeletalMesh(BoneNames, bParentToRoot), false);
		return Skeleton;
	}

	// Returns the registry reference pose of a skeletal mesh or a skeletal mesh component, and generates it off the game thread if it does not exist.
	// Off the game thread, the generation maps the bones by name and does not add the missing bones to the skeleton.
	// The task writes the handle through a reference, because the future of a task that returns the handle keeps a copy alive.
	template<typename SourceType>
	static FDataHandle GetOrGenerateReferencePoseOffGameThread(SourceType* Source)
	{
		FDataHandle ReferencePoseHandle;
		Async(EAsyncExecution::Thread, [Source, &ReferencePoseHandle]()
			{
				ReferencePoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(Source);
			}).Wait();
		return ReferencePoseHandle;
	}

	// A reference pose stores skeleton bone indices, which change when the skeleton hierarchy changes.
	// The systems that hold a pose run their initialization once, so the registry updates the pose in place.
	// The registry must also update a pose that its cache dropped, because a system can still hold it.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUpdateAfterSkeletonHierarchyChangeTest, "Animation.UAF.ReferencePose.UpdateAfterSkeletonHierarchyChange", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUpdateAfterSkeletonHierarchyChangeTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName });
		UE_RETURN_ON_ERROR(Skeleton->GetReferenceSkeleton().GetNum() == 1, TEXT("Failed to build the test skeleton"));

		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);

		AddExpectedMessagePlain(TEXT("is missing 1 bones that SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMesh);
		UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));

		// The handle keeps the pose alive after the cache drops it.
		FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh);

		const UE::UAF::FReferencePose& ReferencePose = ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>();
		const FBoneIndexType ChildLODBoneIndex = ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1);
		const uint32 SerialNumber = ReferencePose.GetSerialNumber();
		UE_RETURN_ON_ERROR(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex) == INVALID_BONE_INDEX, TEXT("Expected the child bone to be missing from the skeleton"));

		// The registry registers its hierarchy change delegate on the game thread, during an update.
		// No hierarchy change is pending, so the update does not change the pose.
		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();
		TestEqual(TEXT("Serial number after an update with no hierarchy change"), static_cast<int64>(ReferencePose.GetSerialNumber()), static_cast<int64>(SerialNumber));

		// Change the skeleton hierarchy.
		// The change broadcasts the hierarchy change delegate.
		UE_RETURN_ON_ERROR(Skeleton->MergeAllBonesToBoneTree(SkeletalMesh, false), TEXT("Failed to add the child bone to the skeleton"));
		const int32 ChildSkeletonBoneIndex = Skeleton->GetReferenceSkeleton().FindBoneIndex(ChildBoneName);
		UE_RETURN_ON_ERROR(ChildSkeletonBoneIndex != INDEX_NONE, TEXT("Expected the child bone in the skeleton"));

		// Systems can read the pose until the update runs, so the delegate itself must not modify the pose.
		TestEqual(TEXT("Serial number before the deferred update"), static_cast<int64>(ReferencePose.GetSerialNumber()), static_cast<int64>(SerialNumber));

		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		const uint32 UpdatedSerialNumber = ReferencePose.GetSerialNumber();
		TestNotEqual(TEXT("Serial number after the update"), static_cast<int64>(UpdatedSerialNumber), static_cast<int64>(SerialNumber));
		TestEqual(TEXT("Skeleton bone index of the child bone after the update"), static_cast<int32>(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex)), ChildSkeletonBoneIndex);
		TestEqual(TEXT("LOD bone index of the child bone after the update"), static_cast<int32>(ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1)), static_cast<int32>(ChildLODBoneIndex));

		// A second update without a new hierarchy change does nothing.
		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();
		TestEqual(TEXT("Serial number after an update with no pending change"), static_cast<int64>(ReferencePose.GetSerialNumber()), static_cast<int64>(UpdatedSerialNumber));

		return true;
	}

	// The engine runs the update on a later frame, with no call from the test.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUpdateRunsOnNextFrameTest, "Animation.UAF.ReferencePose.UpdateRunsOnNextFrame", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUpdateRunsOnNextFrameTest::RunTest(const FString& InParameters)
	{
		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));

		// The latent command runs on later frames, so keep the assets alive until it finishes.
		TStrongObjectPtr<USkeleton> Skeleton(CreateSkeleton({ RootBoneName }));
		TStrongObjectPtr<USkeletalMesh> SkeletalMesh(CreateSkeletalMesh({ RootBoneName, ChildBoneName }));
		SkeletalMesh->SetSkeleton(Skeleton.Get());

		AddExpectedMessagePlain(TEXT("is missing 1 bones that SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMesh.Get());
		UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));
		FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh.Get());

		const uint32 SerialNumber = ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetSerialNumber();
		UE_RETURN_ON_ERROR(Skeleton->MergeAllBonesToBoneTree(SkeletalMesh.Get(), false), TEXT("Failed to add the child bone to the skeleton"));

		constexpr int32 MaxNumFrames = 10;
		TSharedRef<int32> NumFramesWaited = MakeShared<int32>(0);
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Skeleton, SkeletalMesh, ReferencePoseHandle, SerialNumber, NumFramesWaited]()
			{
				if (ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetSerialNumber() != SerialNumber)
				{
					return true;
				}

				if (++(*NumFramesWaited) > MaxNumFrames)
				{
					AddError(FString::Printf(TEXT("The reference pose did not update within %d frames"), MaxNumFrames));
					return true;
				}

				return false;
			}));

		return true;
	}

	// A virtual bone edit rebuilds the bones of each mesh of the skeleton.
	// The pose then holds mesh bone indices that no longer match the mesh, so an update would pair them with the wrong skeleton bones.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUpdateSkipsPoseAfterVirtualBoneRemovedTest, "Animation.UAF.ReferencePose.UpdateSkipsPoseAfterVirtualBoneRemoved", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUpdateSkipsPoseAfterVirtualBoneRemovedTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));
		const FName FirstVirtualBoneName(TEXT("VB First"));
		const FName SecondVirtualBoneName(TEXT("VB Second"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName, ChildBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh); };

		// The skeleton adds each virtual bone to the meshes that use it.
		UE_RETURN_ON_ERROR(Skeleton->AddNewNamedVirtualBone(RootBoneName, ChildBoneName, FirstVirtualBoneName), TEXT("Failed to add the first virtual bone"));
		UE_RETURN_ON_ERROR(Skeleton->AddNewNamedVirtualBone(ChildBoneName, RootBoneName, SecondVirtualBoneName), TEXT("Failed to add the second virtual bone"));
		UE_RETURN_ON_ERROR(SkeletalMesh->GetRefSkeleton().GetNum() == 4, TEXT("Expected the virtual bones in the mesh"));

		FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMesh);
		UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));

		const UE::UAF::FReferencePose& ReferencePose = ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>();
		UE_RETURN_ON_ERROR(ReferencePose.GetLODBoneIndexToMeshBoneIndexMap(0).Num() == 4, TEXT("Expected the virtual bones in the reference pose"));
		const uint32 SerialNumber = ReferencePose.GetSerialNumber();

		// Removing the first virtual bone moves the second virtual bone to a lower mesh bone index.
		Skeleton->RemoveVirtualBones({ FirstVirtualBoneName });
		UE_RETURN_ON_ERROR(SkeletalMesh->GetRefSkeleton().GetNum() == 3, TEXT("Expected the mesh to lose the first virtual bone"));

		AddExpectedMessagePlain(TEXT("no longer matches the bones of SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		TestEqual(TEXT("Serial number of the pose that no longer matches its mesh"), static_cast<int64>(ReferencePose.GetSerialNumber()), static_cast<int64>(SerialNumber));

		// The registry drops the pose from its cache, so the next request generates a pose that matches the mesh.
		FDataHandle NewReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMesh);
		UE_RETURN_ON_ERROR(NewReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed after the update"));
		TestTrue(TEXT("The registry generates a new pose after the update"), NewReferencePoseHandle.GetPtr<UE::UAF::FReferencePose>() != ReferencePoseHandle.GetPtr<UE::UAF::FReferencePose>());
		TestEqual(TEXT("Number of LOD bones of the new pose"), NewReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetLODBoneIndexToMeshBoneIndexMap(0).Num(), 3);

		return true;
	}

	// After the registry drops a pose that no longer matches its mesh, the inputs of the system get a new pose.
	// The output must get the same new pose, because the old pose has mesh bone indices that the mesh no longer has.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOutputGetsNewPoseAfterVirtualBoneRemovedTest, "Animation.UAF.ReferencePose.OutputGetsNewPoseAfterVirtualBoneRemoved", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FOutputGetsNewPoseAfterVirtualBoneRemovedTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));
		const FName FirstVirtualBoneName(TEXT("VB First"));
		const FName SecondVirtualBoneName(TEXT("VB Second"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName, ChildBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh); };

		UE_RETURN_ON_ERROR(Skeleton->AddNewNamedVirtualBone(RootBoneName, ChildBoneName, FirstVirtualBoneName), TEXT("Failed to add the first virtual bone"));
		UE_RETURN_ON_ERROR(Skeleton->AddNewNamedVirtualBone(ChildBoneName, RootBoneName, SecondVirtualBoneName), TEXT("Failed to add the second virtual bone"));

		FTestSystemOutputAdapter SystemOutputAdapter(SkeletalMesh);
		FUAFSystemOutputComponent SystemOutputComponent;
		FUAFSystemOutputReferencePoseTests::BindSystemOutputAdapter(SystemOutputComponent, SystemOutputAdapter);
		ON_SCOPE_EXIT{ FUAFSystemOutputReferencePoseTests::UnbindSystemOutputAdapter(SystemOutputComponent); };

		FUAFSystemOutputReferencePoseTests::BeginExecution(SystemOutputComponent);
		const UE::UAF::FReferencePose* OldReferencePose = SystemOutputComponent.GetRefPose().ReferencePose.GetPtr<UE::UAF::FReferencePose>();
		UE_RETURN_ON_ERROR(OldReferencePose != nullptr, TEXT("The output did not get a reference pose"));
		UE_RETURN_ON_ERROR(OldReferencePose->GetLODBoneIndexToMeshBoneIndexMap(0).Num() == 4, TEXT("Expected the virtual bones in the reference pose of the output"));

		// Removing the first virtual bone moves the second virtual bone to a lower mesh bone index, so the update cannot update the pose.
		Skeleton->RemoveVirtualBones({ FirstVirtualBoneName });
		AddExpectedMessagePlain(TEXT("no longer matches the bones of SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		// The inputs of the system get the pose that the registry generates after the update.
		FDataHandle CurrentReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMesh);
		UE_RETURN_ON_ERROR(CurrentReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed after the update"));
		UE_RETURN_ON_ERROR(CurrentReferencePoseHandle.GetPtr<UE::UAF::FReferencePose>() != OldReferencePose, TEXT("Expected the registry to generate a new pose after the update"));

		FUAFSystemOutputReferencePoseTests::BeginExecution(SystemOutputComponent);
		TestTrue(TEXT("The output uses the current pose of the registry"), SystemOutputComponent.GetRefPose().ReferencePose.GetPtr<UE::UAF::FReferencePose>() == CurrentReferencePoseHandle.GetPtr<UE::UAF::FReferencePose>());

		return true;
	}

	// The output pose points to its reference pose with a raw pointer, and other systems can read the output pose before the next write.
	// So the output component must keep the old reference pose alive until a write prepares the output pose for the new reference pose.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOutputKeepsOldPoseAliveUntilWriteTest, "Animation.UAF.ReferencePose.OutputKeepsOldPoseAliveUntilWrite", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FOutputKeepsOldPoseAliveUntilWriteTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));
		const FName FirstVirtualBoneName(TEXT("VB First"));
		const FName SecondVirtualBoneName(TEXT("VB Second"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName, ChildBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh); };

		UE_RETURN_ON_ERROR(Skeleton->AddNewNamedVirtualBone(RootBoneName, ChildBoneName, FirstVirtualBoneName), TEXT("Failed to add the first virtual bone"));
		UE_RETURN_ON_ERROR(Skeleton->AddNewNamedVirtualBone(ChildBoneName, RootBoneName, SecondVirtualBoneName), TEXT("Failed to add the second virtual bone"));

		FTestSystemOutputAdapter SystemOutputAdapter(SkeletalMesh);
		FUAFSystemOutputComponent SystemOutputComponent;
		FUAFSystemOutputReferencePoseTests::BindSystemOutputAdapter(SystemOutputComponent, SystemOutputAdapter);
		ON_SCOPE_EXIT{ FUAFSystemOutputReferencePoseTests::UnbindSystemOutputAdapter(SystemOutputComponent); };

		FUAFSystemOutputReferencePoseTests::BeginExecution(SystemOutputComponent);
		const UE::UAF::FReferencePose* OldReferencePose = SystemOutputComponent.GetRefPose().ReferencePose.GetPtr<UE::UAF::FReferencePose>();
		UE_RETURN_ON_ERROR(OldReferencePose != nullptr, TEXT("The output did not get a reference pose"));
		FUAFSystemOutputReferencePoseTests::PreparePose(SystemOutputComponent);

		// The update cannot update the pose, so the registry drops it from its cache, and the output component holds the only handle.
		Skeleton->RemoveVirtualBones({ FirstVirtualBoneName });
		AddExpectedMessagePlain(TEXT("no longer matches the bones of SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		const int32 NumTrackedReferencePoses = FDataRegistry::Get()->GetNumTrackedReferencePoses();

		FUAFSystemOutputReferencePoseTests::BeginExecution(SystemOutputComponent);
		const UE::UAF::FReferencePose* NewReferencePose = SystemOutputComponent.GetRefPose().ReferencePose.GetPtr<UE::UAF::FReferencePose>();
		UE_RETURN_ON_ERROR(NewReferencePose != nullptr && NewReferencePose != OldReferencePose, TEXT("Expected the output to get a new pose"));
		UE_RETURN_ON_ERROR(FUAFSystemOutputReferencePoseTests::GetPoseReferencePose(SystemOutputComponent) == OldReferencePose, TEXT("Expected the output pose to use the old pose until the next write"));

		// The new pose is tracked, and the old pose must stay alive.
		TestEqual(TEXT("Number of tracked poses before the write"), FDataRegistry::Get()->GetNumTrackedReferencePoses(), NumTrackedReferencePoses + 1);

		// A frame with no write must keep the old pose, because the output pose still uses it.
		FUAFSystemOutputReferencePoseTests::BeginExecution(SystemOutputComponent);
		TestTrue(TEXT("The output pose uses the old pose after a frame with no write"), SystemOutputComponent.GetCurrentPose().LODPose.RefPose == OldReferencePose);
		TestEqual(TEXT("Number of tracked poses after a frame with no write"), FDataRegistry::Get()->GetNumTrackedReferencePoses(), NumTrackedReferencePoses + 1);

		// After a write, the output pose uses the new pose, so the next OnBeginExecution releases the old pose.
		FUAFSystemOutputReferencePoseTests::PreparePose(SystemOutputComponent);
		FUAFSystemOutputReferencePoseTests::BeginExecution(SystemOutputComponent);
		TestEqual(TEXT("Number of tracked poses after the write"), FDataRegistry::Get()->GetNumTrackedReferencePoses(), NumTrackedReferencePoses);

		return true;
	}

	// A write can prepare the output pose for an empty reference pose, after a generation failed.
	// While the output pose is not valid, ReadOutput does not refresh the copies that readers made of the output pose, and those copies still point to the old reference pose.
	// So the output component must keep the old reference pose alive while the output pose is not valid.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOutputKeepsOldPoseAliveWhileOutputPoseIsInvalidTest, "Animation.UAF.ReferencePose.OutputKeepsOldPoseAliveWhileOutputPoseIsInvalid", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FOutputKeepsOldPoseAliveWhileOutputPoseIsInvalidTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));
		const FName FirstVirtualBoneName(TEXT("VB First"));
		const FName SecondVirtualBoneName(TEXT("VB Second"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName, ChildBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh); };

		UE_RETURN_ON_ERROR(Skeleton->AddNewNamedVirtualBone(RootBoneName, ChildBoneName, FirstVirtualBoneName), TEXT("Failed to add the first virtual bone"));
		UE_RETURN_ON_ERROR(Skeleton->AddNewNamedVirtualBone(ChildBoneName, RootBoneName, SecondVirtualBoneName), TEXT("Failed to add the second virtual bone"));

		FTestSystemOutputAdapter SystemOutputAdapter(SkeletalMesh);
		FUAFSystemOutputComponent SystemOutputComponent;
		FUAFSystemOutputReferencePoseTests::BindSystemOutputAdapter(SystemOutputComponent, SystemOutputAdapter);
		ON_SCOPE_EXIT{ FUAFSystemOutputReferencePoseTests::UnbindSystemOutputAdapter(SystemOutputComponent); };

		FUAFSystemOutputReferencePoseTests::BeginExecution(SystemOutputComponent);
		const UE::UAF::FReferencePose* OldReferencePose = SystemOutputComponent.GetRefPose().ReferencePose.GetPtr<UE::UAF::FReferencePose>();
		UE_RETURN_ON_ERROR(OldReferencePose != nullptr, TEXT("The output did not get a reference pose"));
		FUAFSystemOutputReferencePoseTests::PreparePose(SystemOutputComponent);

		// Removing the first virtual bone moves the second virtual bone to a lower mesh bone index, so the registry cannot update the pose.
		// The registry drops the pose from its cache, and the output component holds the only handle to the pose.
		Skeleton->RemoveVirtualBones({ FirstVirtualBoneName });
		AddExpectedMessagePlain(TEXT("no longer matches the bones of SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		// The generation fails for a mesh with no skeleton, and the registry stores an empty reference pose.
		SkeletalMesh->SetSkeleton(nullptr);
		AddExpectedMessagePlain(TEXT("No Skeleton."), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		const int32 NumTrackedReferencePoses = FDataRegistry::Get()->GetNumTrackedReferencePoses();

		FUAFSystemOutputReferencePoseTests::BeginExecution(SystemOutputComponent);
		const UE::UAF::FReferencePose* EmptyReferencePose = SystemOutputComponent.GetRefPose().ReferencePose.GetPtr<UE::UAF::FReferencePose>();
		UE_RETURN_ON_ERROR(EmptyReferencePose != nullptr && EmptyReferencePose != OldReferencePose && !EmptyReferencePose->IsValid(), TEXT("Expected the output to get an empty pose"));

		// A write prepares the output pose for the empty pose, so the output pose is not valid.
		FUAFSystemOutputReferencePoseTests::PreparePose(SystemOutputComponent);
		UE_RETURN_ON_ERROR(!SystemOutputComponent.GetCurrentPose().LODPose.IsValid(), TEXT("Expected the output pose to be invalid"));

		// The next OnBeginExecution must keep the old pose, so the tracked poses still include it.
		FUAFSystemOutputReferencePoseTests::BeginExecution(SystemOutputComponent);
		TestEqual(TEXT("Number of tracked poses while the output pose is not valid"), FDataRegistry::Get()->GetNumTrackedReferencePoses(), NumTrackedReferencePoses);

		// The registry drops the empty pose, and the mesh gets its skeleton back, so the next request generates a valid pose.
		// The output component then holds the only handle to the empty pose, and the output pose still points to the empty pose.
		FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh);
		SkeletalMesh->SetSkeleton(Skeleton);

		FUAFSystemOutputReferencePoseTests::BeginExecution(SystemOutputComponent);
		const UE::UAF::FReferencePose* NewReferencePose = SystemOutputComponent.GetRefPose().ReferencePose.GetPtr<UE::UAF::FReferencePose>();
		UE_RETURN_ON_ERROR(NewReferencePose != nullptr && NewReferencePose->IsValid(), TEXT("Expected the output to get a valid pose"));

		// The output component releases the empty pose, so the output pose must not point to the empty pose any more.
		// Compare only the pointers, because the test must not dereference a pointer to a released pose.
		UE_RETURN_ON_ERROR(SystemOutputComponent.GetCurrentPose().LODPose.RefPose != EmptyReferencePose, TEXT("Expected the output pose to stop pointing to the released empty pose"));
		TestEqual(TEXT("Number of tracked poses after the new pose"), FDataRegistry::Get()->GetNumTrackedReferencePoses(), NumTrackedReferencePoses + 1);

		// After a write, the output pose is valid on the new pose, so the next OnBeginExecution releases the old pose.
		FUAFSystemOutputReferencePoseTests::PreparePose(SystemOutputComponent);
		FUAFSystemOutputReferencePoseTests::BeginExecution(SystemOutputComponent);
		TestEqual(TEXT("Number of tracked poses after a write on the new pose"), FDataRegistry::Get()->GetNumTrackedReferencePoses(), NumTrackedReferencePoses);

		return true;
	}

	// A reader keeps a copy of the output pose between reads, and the copy points to its reference pose with a raw pointer.
	// A reader that skips a frame can hold a copy on a reference pose that the output component released after a later write.
	// If the output pose is then not valid, ReadOutput does not refresh the copy, so the refresh must clear the copy instead.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReaderCopyClearedWhileOutputPoseIsInvalidTest, "Animation.UAF.ReferencePose.ReaderCopyClearedWhileOutputPoseIsInvalid", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FReaderCopyClearedWhileOutputPoseIsInvalidTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));
		const FName FirstVirtualBoneName(TEXT("VB First"));
		const FName SecondVirtualBoneName(TEXT("VB Second"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName, ChildBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh); };

		UE_RETURN_ON_ERROR(Skeleton->AddNewNamedVirtualBone(RootBoneName, ChildBoneName, FirstVirtualBoneName), TEXT("Failed to add the first virtual bone"));
		UE_RETURN_ON_ERROR(Skeleton->AddNewNamedVirtualBone(ChildBoneName, RootBoneName, SecondVirtualBoneName), TEXT("Failed to add the second virtual bone"));

		FTestSystemOutputAdapter SystemOutputAdapter(SkeletalMesh);
		FUAFSystemOutputComponent SystemOutputComponent;
		FUAFSystemOutputReferencePoseTests::BindSystemOutputAdapter(SystemOutputComponent, SystemOutputAdapter);
		ON_SCOPE_EXIT{ FUAFSystemOutputReferencePoseTests::UnbindSystemOutputAdapter(SystemOutputComponent); };

		// First frame: the output writes a valid pose on the first reference pose, and the reader copies it.
		FUAFSystemOutputReferencePoseTests::BeginExecution(SystemOutputComponent);
		const UE::UAF::FReferencePose* FirstReferencePose = SystemOutputComponent.GetRefPose().ReferencePose.GetPtr<UE::UAF::FReferencePose>();
		UE_RETURN_ON_ERROR(FirstReferencePose != nullptr, TEXT("The output did not get a reference pose"));
		FUAFSystemOutputReferencePoseTests::WritePose(SystemOutputComponent);

		uint32 ReaderSerialNumber = 0;
		FAnimNextGraphLODPose ReaderPose;
		UE_RETURN_ON_ERROR(FUAFSystemOutputReferencePoseTests::RefreshPoseCopy(SystemOutputComponent, ReaderSerialNumber, ReaderPose), TEXT("Expected the reader to copy the output pose"));
		UE_RETURN_ON_ERROR(ReaderPose.LODPose.RefPose == FirstReferencePose, TEXT("Expected the reader copy to use the first reference pose"));

		// Removing the first virtual bone moves the second virtual bone to a lower mesh bone index, so the registry cannot update the pose.
		// The registry drops the pose from its cache, and the output component holds the only handle to the pose.
		Skeleton->RemoveVirtualBones({ FirstVirtualBoneName });
		AddExpectedMessagePlain(TEXT("no longer matches the bones of SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		// Second frame: the output gets a second reference pose and writes a valid pose on it.
		// The reader does not read.
		FUAFSystemOutputReferencePoseTests::BeginExecution(SystemOutputComponent);
		const UE::UAF::FReferencePose* SecondReferencePose = SystemOutputComponent.GetRefPose().ReferencePose.GetPtr<UE::UAF::FReferencePose>();
		UE_RETURN_ON_ERROR(SecondReferencePose != nullptr && SecondReferencePose != FirstReferencePose, TEXT("Expected the output to get a second reference pose"));
		FUAFSystemOutputReferencePoseTests::WritePose(SystemOutputComponent);
		UE_RETURN_ON_ERROR(SystemOutputComponent.GetCurrentPose().LODPose.IsValid(), TEXT("Expected a valid output pose on the second reference pose"));

		// The registry drops the second pose, and the generation fails for a mesh with no skeleton, so the next request gets an empty pose.
		FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh);
		SkeletalMesh->SetSkeleton(nullptr);
		AddExpectedMessagePlain(TEXT("No Skeleton."), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);

		const int32 NumTrackedReferencePoses = FDataRegistry::Get()->GetNumTrackedReferencePoses();

		// Third frame: the output pose is valid on the second pose, so OnBeginExecution releases the first pose.
		// The output then gets the empty pose.
		FUAFSystemOutputReferencePoseTests::BeginExecution(SystemOutputComponent);
		TestEqual(TEXT("Number of tracked poses after the release of the first pose"), FDataRegistry::Get()->GetNumTrackedReferencePoses(), NumTrackedReferencePoses - 1);

		const UE::UAF::FReferencePose* EmptyReferencePose = SystemOutputComponent.GetRefPose().ReferencePose.GetPtr<UE::UAF::FReferencePose>();
		UE_RETURN_ON_ERROR(EmptyReferencePose != nullptr && !EmptyReferencePose->IsValid(), TEXT("Expected the output to get an empty pose"));

		// A write prepares the output pose for the empty pose, so the output pose is not valid.
		FUAFSystemOutputReferencePoseTests::WritePose(SystemOutputComponent);
		UE_RETURN_ON_ERROR(!SystemOutputComponent.GetCurrentPose().LODPose.IsValid(), TEXT("Expected the output pose to be invalid"));

		// The reader reads again.
		// Its copy must not keep the pointer to the released first pose.
		// Compare only the pointers, because the test must not dereference a pointer to a released pose.
		TestFalse(TEXT("The refresh of the reader copy while the output pose is not valid"), FUAFSystemOutputReferencePoseTests::RefreshPoseCopy(SystemOutputComponent, ReaderSerialNumber, ReaderPose));
		TestTrue(TEXT("The reader copy has no reference pose"), ReaderPose.LODPose.RefPose == nullptr);
		TestEqual(TEXT("The serial number of the reader copy"), ReaderSerialNumber, 0u);

		return true;
	}

	// On the game thread, the linkup of the skeleton adds the missing bones during the generation.
	// That hierarchy change broadcasts before the registry subscribes to the skeleton, so the registry compares the skeleton GUIDs instead.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUpdateAfterChangeDuringGenerationTest, "Animation.UAF.ReferencePose.UpdateAfterChangeDuringGeneration", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUpdateAfterChangeDuringGenerationTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh); };

		UE_RETURN_ON_ERROR(IsInGameThread(), TEXT("Expected the test to run on the game thread"));
		FDataHandle ReferencePoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(SkeletalMesh);
		UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));
		UE_RETURN_ON_ERROR(Skeleton->GetReferenceSkeleton().GetNum() == 2, TEXT("Expected the linkup to add the child bone to the skeleton"));

		const UE::UAF::FReferencePose& ReferencePose = ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>();
		const uint32 SerialNumber = ReferencePose.GetSerialNumber();

		// The generation reads the skeleton after the merge, so the pose already maps the child bone.
		// Only the serial number shows that the registry found the hierarchy change.
		const int32 ChildSkeletonBoneIndex = Skeleton->GetReferenceSkeleton().FindBoneIndex(ChildBoneName);
		UE_RETURN_ON_ERROR(static_cast<int32>(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1))) == ChildSkeletonBoneIndex, TEXT("Expected the generation to map the merged child bone"));

		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		TestNotEqual(TEXT("Serial number after the update"), static_cast<int64>(ReferencePose.GetSerialNumber()), static_cast<int64>(SerialNumber));
		TestEqual(TEXT("Skeleton bone index of the child bone after the update"), static_cast<int32>(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1))), ChildSkeletonBoneIndex);

		return true;
	}

	// An import that overwrites an asset of the same class constructs the new object at the address of the old object.
	// The new skeleton keeps the object key of the old skeleton, but it does not have the hierarchy change delegate of the registry.
	// The registry must still update the poses that it tracks for the old skeleton, also when no new pose uses the new skeleton.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUpdateAfterSkeletonReconstructedInPlaceTest, "Animation.UAF.ReferencePose.UpdateAfterSkeletonReconstructedInPlace", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUpdateAfterSkeletonReconstructedInPlaceTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));
		const FName SkeletonName(TEXT("UAFTest_ReconstructedSkeleton"));

		USkeleton* Skeleton = NewObject<USkeleton>(GetTransientPackage(), SkeletonName);
		UE_RETURN_ON_ERROR(Skeleton->MergeAllBonesToBoneTree(CreateSkeletalMesh({ RootBoneName }), false), TEXT("Failed to build the test skeleton"));

		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh); };

		// The registry subscribes to the skeleton when it tracks the pose.
		AddExpectedMessagePlain(TEXT("is missing 1 bones that SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMesh);
		UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));

		const UE::UAF::FReferencePose& ReferencePose = ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>();
		const FBoneIndexType ChildLODBoneIndex = ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1);
		const uint32 SerialNumber = ReferencePose.GetSerialNumber();
		UE_RETURN_ON_ERROR(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex) == INVALID_BONE_INDEX, TEXT("Expected the child bone to be missing from the skeleton"));

		// The reconstructed skeleton has the child bone.
		// Its hierarchy changes reach no handler of the registry.
		USkeleton* ReconstructedSkeleton = NewObject<USkeleton>(GetTransientPackage(), SkeletonName);
		UE_RETURN_ON_ERROR(ReconstructedSkeleton == Skeleton, TEXT("Expected the new skeleton at the address of the old skeleton"));
		UE_RETURN_ON_ERROR(ReconstructedSkeleton->MergeAllBonesToBoneTree(CreateSkeletalMesh({ RootBoneName, ChildBoneName }), false), TEXT("Failed to build the reconstructed skeleton"));

		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		TestNotEqual(TEXT("Serial number after the update"), static_cast<int64>(ReferencePose.GetSerialNumber()), static_cast<int64>(SerialNumber));
		TestEqual(TEXT("Skeleton bone index of the child bone after the update"), static_cast<int32>(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex)), ReconstructedSkeleton->GetReferenceSkeleton().FindBoneIndex(ChildBoneName));

		return true;
	}

	// The crash in UE-305872: a game thread generation adds bones to a skeleton that a live pose uses.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUpdateAfterGameThreadGenerationMergesBonesTest, "Animation.UAF.ReferencePose.UpdateAfterGameThreadGenerationMergesBones", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUpdateAfterGameThreadGenerationMergesBonesTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName });

		USkeletalMesh* FirstSkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		FirstSkeletalMesh->SetSkeleton(Skeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(FirstSkeletalMesh); };

		USkeletalMesh* SecondSkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SecondSkeletalMesh->SetSkeleton(Skeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SecondSkeletalMesh); };

		AddExpectedMessagePlain(TEXT("is missing 1 bones that SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FDataHandle FirstReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(FirstSkeletalMesh);
		UE_RETURN_ON_ERROR(FirstReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));

		const UE::UAF::FReferencePose& FirstReferencePose = FirstReferencePoseHandle.GetRef<UE::UAF::FReferencePose>();
		const FBoneIndexType ChildLODBoneIndex = FirstReferencePose.GetLODBoneIndexFromMeshBoneIndex(1);
		const uint32 SerialNumber = FirstReferencePose.GetSerialNumber();

		// On the game thread, the linkup of the skeleton adds the child bone during the generation of the second pose.
		UE_RETURN_ON_ERROR(IsInGameThread(), TEXT("Expected the test to run on the game thread"));
		FDataHandle SecondReferencePoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(SecondSkeletalMesh);
		UE_RETURN_ON_ERROR(SecondReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed for the second mesh"));
		UE_RETURN_ON_ERROR(Skeleton->GetReferenceSkeleton().GetNum() == 2, TEXT("Expected the linkup to add the child bone to the skeleton"));

		TestEqual(TEXT("Serial number of the first pose before the deferred update"), static_cast<int64>(FirstReferencePose.GetSerialNumber()), static_cast<int64>(SerialNumber));

		// A system reads the stale first pose in the same frame, before the update.
		// The first pose does not map the new skeleton bone yet, so only the root bone maps.
		const UE::UAF::FReferencePose& SecondReferencePose = SecondReferencePoseHandle.GetRef<UE::UAF::FReferencePose>();
		{
			const FRemapPoseData& RemapData = FRemapPoseDataPool::Get().GetRemapData(FirstReferencePose, SecondReferencePose);
			UE_RETURN_ON_ERROR(RemapData.SourceToTargetBoneIndexMapPerLOD.Num() == 1 && RemapData.SourceToTargetBoneIndexMapPerLOD[0].Num() == 1, TEXT("Expected one source LOD and one target LOD in the remap data"));
			TestEqual(TEXT("Number of remapped bones before the update"), RemapData.SourceToTargetBoneIndexMapPerLOD[0][0].BoneIndexMap.Num(), 1);
		}

		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		TestNotEqual(TEXT("Serial number of the first pose after the update"), static_cast<int64>(FirstReferencePose.GetSerialNumber()), static_cast<int64>(SerialNumber));
		TestEqual(TEXT("Skeleton bone index of the child bone after the update"), static_cast<int32>(FirstReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex)), Skeleton->GetReferenceSkeleton().FindBoneIndex(ChildBoneName));

		// The new serial number makes the pool rebuild the remap data, so the child bone maps too.
		{
			const FRemapPoseData& RemapData = FRemapPoseDataPool::Get().GetRemapData(FirstReferencePose, SecondReferencePose);
			UE_RETURN_ON_ERROR(RemapData.SourceToTargetBoneIndexMapPerLOD.Num() == 1 && RemapData.SourceToTargetBoneIndexMapPerLOD[0].Num() == 1, TEXT("Expected one source LOD and one target LOD in the remap data"));
			TestEqual(TEXT("Number of remapped bones after the update"), RemapData.SourceToTargetBoneIndexMapPerLOD[0][0].BoneIndexMap.Num(), 2);
		}

		return true;
	}

	// Removing a skeleton bone moves the skeleton bone indices of the bones after it.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUpdateAfterSkeletonBonesRemovedTest, "Animation.UAF.ReferencePose.UpdateAfterSkeletonBonesRemoved", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUpdateAfterSkeletonBonesRemovedTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName RemovedBoneName(TEXT("RemovedBone"));
		const FName KeptBoneName(TEXT("KeptBone"));

		constexpr bool bParentToRoot = true;
		USkeleton* Skeleton = CreateSkeleton({ RootBoneName, RemovedBoneName, KeptBoneName }, bParentToRoot);
		UE_RETURN_ON_ERROR(Skeleton->GetReferenceSkeleton().FindBoneIndex(KeptBoneName) == 2, TEXT("Failed to build the test skeleton"));

		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, KeptBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh); };

		FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMesh);
		UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));

		const UE::UAF::FReferencePose& ReferencePose = ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>();
		const FBoneIndexType KeptLODBoneIndex = ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1);
		UE_RETURN_ON_ERROR(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(KeptLODBoneIndex) == 2, TEXT("Expected the kept bone at skeleton bone index 2"));

		Skeleton->RemoveBonesFromSkeleton({ RemovedBoneName }, false);
		UE_RETURN_ON_ERROR(Skeleton->GetReferenceSkeleton().FindBoneIndex(KeptBoneName) == 1, TEXT("Expected the kept bone at skeleton bone index 1 after the removal"));

		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		TestEqual(TEXT("Skeleton bone index of the kept bone after the update"), static_cast<int32>(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(KeptLODBoneIndex)), 1);
		TestEqual(TEXT("Size of the map from skeleton bones to LOD bones after the update"), ReferencePose.GetSkeletonBoneIndexToLODBoneIndexMap().Num(), 2);

		return true;
	}

	// A hierarchy change of one skeleton must not update the poses of another skeleton.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUpdateOnlyPosesOfChangedSkeletonTest, "Animation.UAF.ReferencePose.UpdateOnlyPosesOfChangedSkeleton", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUpdateOnlyPosesOfChangedSkeletonTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));

		USkeleton* ChangedSkeleton = CreateSkeleton({ RootBoneName });
		USkeleton* UnchangedSkeleton = CreateSkeleton({ RootBoneName });

		USkeletalMesh* FirstSkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		FirstSkeletalMesh->SetSkeleton(ChangedSkeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(FirstSkeletalMesh); };

		USkeletalMesh* SecondSkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SecondSkeletalMesh->SetSkeleton(ChangedSkeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SecondSkeletalMesh); };

		USkeletalMesh* OtherSkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		OtherSkeletalMesh->SetSkeleton(UnchangedSkeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(OtherSkeletalMesh); };

		AddExpectedMessagePlain(TEXT("is missing 1 bones that SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 3);

		// The second pose of the changed skeleton uses the subscription of the first pose.
		FDataHandle FirstReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(FirstSkeletalMesh);
		FDataHandle SecondReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SecondSkeletalMesh);
		FDataHandle OtherReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(OtherSkeletalMesh);
		UE_RETURN_ON_ERROR(FirstReferencePoseHandle.IsValid() && SecondReferencePoseHandle.IsValid() && OtherReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));

		const uint32 FirstSerialNumber = FirstReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetSerialNumber();
		const uint32 SecondSerialNumber = SecondReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetSerialNumber();
		const uint32 OtherSerialNumber = OtherReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetSerialNumber();

		UE_RETURN_ON_ERROR(ChangedSkeleton->MergeAllBonesToBoneTree(FirstSkeletalMesh, false), TEXT("Failed to add the child bone to the skeleton"));
		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		TestNotEqual(TEXT("Serial number of the first pose of the changed skeleton"), static_cast<int64>(FirstReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetSerialNumber()), static_cast<int64>(FirstSerialNumber));
		TestNotEqual(TEXT("Serial number of the second pose of the changed skeleton"), static_cast<int64>(SecondReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetSerialNumber()), static_cast<int64>(SecondSerialNumber));
		TestEqual(TEXT("Serial number of the pose of the other skeleton"), static_cast<int64>(OtherReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetSerialNumber()), static_cast<int64>(OtherSerialNumber));

		return true;
	}

	// Most systems get the reference pose of a skeletal mesh component, which the registry caches with its own key.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUpdateComponentPoseAfterSkeletonHierarchyChangeTest, "Animation.UAF.ReferencePose.UpdateComponentPoseAfterSkeletonHierarchyChange", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUpdateComponentPoseAfterSkeletonHierarchyChangeTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);

		// The component is not registered, so the generation reads the render data of the skeletal mesh.
		USkeletalMeshComponent* SkeletalMeshComponent = NewObject<USkeletalMeshComponent>(GetTransientPackage());
		SkeletalMeshComponent->SetSkeletalMeshAsset(SkeletalMesh);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SkeletalMeshComponent); };

		AddExpectedMessagePlain(TEXT("is missing 1 bones that SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMeshComponent);
		UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));

		const UE::UAF::FReferencePose& ReferencePose = ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>();
		const FBoneIndexType ChildLODBoneIndex = ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1);
		const uint32 SerialNumber = ReferencePose.GetSerialNumber();
		UE_RETURN_ON_ERROR(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex) == INVALID_BONE_INDEX, TEXT("Expected the child bone to be missing from the skeleton"));

		UE_RETURN_ON_ERROR(Skeleton->MergeAllBonesToBoneTree(SkeletalMesh, false), TEXT("Failed to add the child bone to the skeleton"));
		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		TestNotEqual(TEXT("Serial number after the update"), static_cast<int64>(ReferencePose.GetSerialNumber()), static_cast<int64>(SerialNumber));
		TestEqual(TEXT("Skeleton bone index of the child bone after the update"), static_cast<int32>(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(ChildLODBoneIndex)), Skeleton->GetReferenceSkeleton().FindBoneIndex(ChildBoneName));

		return true;
	}

	// The registry removes a component pose that no longer matches its mesh, so the next request for the component generates a new pose.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUpdateDropsComponentPoseAfterVirtualBoneRemovedTest, "Animation.UAF.ReferencePose.UpdateDropsComponentPoseAfterVirtualBoneRemoved", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUpdateDropsComponentPoseAfterVirtualBoneRemovedTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));
		const FName VirtualBoneName(TEXT("VB Root"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName, ChildBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);

		USkeletalMeshComponent* SkeletalMeshComponent = NewObject<USkeletalMeshComponent>(GetTransientPackage());
		SkeletalMeshComponent->SetSkeletalMeshAsset(SkeletalMesh);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SkeletalMeshComponent); };

		UE_RETURN_ON_ERROR(Skeleton->AddNewNamedVirtualBone(RootBoneName, ChildBoneName, VirtualBoneName), TEXT("Failed to add the virtual bone"));
		UE_RETURN_ON_ERROR(SkeletalMesh->GetRefSkeleton().GetNum() == 3, TEXT("Expected the virtual bone in the mesh"));

		FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMeshComponent);
		UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));
		UE_RETURN_ON_ERROR(ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetLODBoneIndexToMeshBoneIndexMap(0).Num() == 3, TEXT("Expected the virtual bone in the reference pose"));

		Skeleton->RemoveVirtualBones({ VirtualBoneName });
		UE_RETURN_ON_ERROR(SkeletalMesh->GetRefSkeleton().GetNum() == 2, TEXT("Expected the mesh to lose the virtual bone"));

		AddExpectedMessagePlain(TEXT("no longer matches the bones of SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		FDataHandle NewReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMeshComponent);
		UE_RETURN_ON_ERROR(NewReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed after the update"));
		TestTrue(TEXT("The registry generates a new pose for the component after the update"), NewReferencePoseHandle.GetPtr<UE::UAF::FReferencePose>() != ReferencePoseHandle.GetPtr<UE::UAF::FReferencePose>());
		TestEqual(TEXT("Number of LOD bones of the new pose"), NewReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetLODBoneIndexToMeshBoneIndexMap(0).Num(), 2);

		return true;
	}

	// The update runs while systems hold the poses, so it must not change the skeleton again.
	// The update maps the mesh bones that the skeleton has, and leaves the other mesh bones unmapped.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUpdateDoesNotMergeMissingBonesTest, "Animation.UAF.ReferencePose.UpdateDoesNotMergeMissingBones", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUpdateDoesNotMergeMissingBonesTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName FirstBoneName(TEXT("First"));
		const FName SecondBoneName(TEXT("Second"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, FirstBoneName, SecondBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh); };

		AddExpectedMessagePlain(TEXT("is missing 2 bones that SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMesh);
		UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));

		const UE::UAF::FReferencePose& ReferencePose = ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>();
		const FBoneIndexType FirstLODBoneIndex = ReferencePose.GetLODBoneIndexFromMeshBoneIndex(1);
		const FBoneIndexType SecondLODBoneIndex = ReferencePose.GetLODBoneIndexFromMeshBoneIndex(2);

		// Add only the first bone to the skeleton.
		UE_RETURN_ON_ERROR(Skeleton->MergeAllBonesToBoneTree(CreateSkeletalMesh({ RootBoneName, FirstBoneName }), false), TEXT("Failed to add the first bone to the skeleton"));

		// The update runs on the game thread, where the linkup of the skeleton would add the second bone.
		AddExpectedMessagePlain(TEXT("is missing 1 bones that SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		TestEqual(TEXT("Number of skeleton bones after the update"), Skeleton->GetReferenceSkeleton().GetNum(), 2);
		TestEqual(TEXT("Skeleton bone index of the first bone after the update"), static_cast<int32>(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(FirstLODBoneIndex)), Skeleton->GetReferenceSkeleton().FindBoneIndex(FirstBoneName));
		TestEqual(TEXT("Skeleton bone index of the second bone after the update"), static_cast<int32>(ReferencePose.GetSkeletonBoneIndexFromLODBoneIndex(SecondLODBoneIndex)), static_cast<int32>(INVALID_BONE_INDEX));

		return true;
	}

	// The registry must stop tracking a pose before it frees the pose, so that an update never writes to freed memory.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFreedPoseIsNotTrackedTest, "Animation.UAF.ReferencePose.FreedPoseIsNotTracked", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FFreedPoseIsNotTrackedTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName, ChildBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);

		const int32 NumTrackedReferencePoses = FDataRegistry::Get()->GetNumTrackedReferencePoses();

		{
			FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMesh);
			UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));
			TestEqual(TEXT("Number of tracked poses with the pose alive"), FDataRegistry::Get()->GetNumTrackedReferencePoses(), NumTrackedReferencePoses + 1);

			FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh);
		}

		TestEqual(TEXT("Number of tracked poses after the pose is freed"), FDataRegistry::Get()->GetNumTrackedReferencePoses(), NumTrackedReferencePoses);

		return true;
	}

	// The registry must free the pose and drop the collected skeleton, also when an update for the skeleton is pending.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUpdateIgnoresCollectedSkeletonTest, "Animation.UAF.ReferencePose.UpdateIgnoresCollectedSkeleton", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUpdateIgnoresCollectedSkeletonTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));

		// Collect the garbage of earlier tests first, so the next collection removes only the objects of this test.
		FUtils::CleanupAfterTests();
		const int32 NumTrackedReferencePoses = FDataRegistry::Get()->GetNumTrackedReferencePoses();
		const int32 NumSubscribedSkeletons = FDataRegistry::Get()->GetNumSubscribedSkeletons();

		{
			USkeleton* Skeleton = CreateSkeleton({ RootBoneName });
			USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
			SkeletalMesh->SetSkeleton(Skeleton);

			AddExpectedMessagePlain(TEXT("is missing 1 bones that SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMesh);
			UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));
			TestEqual(TEXT("Number of subscribed skeletons with the pose alive"), FDataRegistry::Get()->GetNumSubscribedSkeletons(), NumSubscribedSkeletons + 1);

			// Subscribe to the skeleton, then change its hierarchy, so an update for the skeleton is pending.
			FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();
			UE_RETURN_ON_ERROR(Skeleton->MergeAllBonesToBoneTree(SkeletalMesh, false), TEXT("Failed to add the child bone to the skeleton"));

			FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh);
		}

		// Nothing references the skeleton and the mesh now, so the collection removes them.
		// The cleanup also resets the transaction buffer, which can reference the skeleton after the merge.
		FUtils::CleanupAfterTests();
		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		TestEqual(TEXT("Number of tracked poses after the collection"), FDataRegistry::Get()->GetNumTrackedReferencePoses(), NumTrackedReferencePoses);
		TestEqual(TEXT("Number of subscribed skeletons after the collection"), FDataRegistry::Get()->GetNumSubscribedSkeletons(), NumSubscribedSkeletons);

		return true;
	}

	// A pose that is freed while an update for its skeleton is pending must leave the tracked poses, so the update does not write to freed memory.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUpdateSkipsPoseFreedWhilePendingTest, "Animation.UAF.ReferencePose.UpdateSkipsPoseFreedWhilePending", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUpdateSkipsPoseFreedWhilePendingTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);

		const int32 NumTrackedReferencePoses = FDataRegistry::Get()->GetNumTrackedReferencePoses();

		{
			AddExpectedMessagePlain(TEXT("is missing 1 bones that SkeletalMesh"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
			FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMesh);
			UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));

			// Subscribe to the skeleton, then change its hierarchy, so an update for the skeleton is pending.
			FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();
			UE_RETURN_ON_ERROR(Skeleton->MergeAllBonesToBoneTree(SkeletalMesh, false), TEXT("Failed to add the child bone to the skeleton"));

			// The handle and the cache entry are the last references, so the pose is freed here.
			FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh);
		}

		TestEqual(TEXT("Number of tracked poses after the pose is freed"), FDataRegistry::Get()->GetNumTrackedReferencePoses(), NumTrackedReferencePoses);

		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();
		TestEqual(TEXT("Number of tracked poses after the update"), FDataRegistry::Get()->GetNumTrackedReferencePoses(), NumTrackedReferencePoses);

		return true;
	}

	// Threads that generate the pose of the same mesh at the same time all get the pose that the cache holds.
	// A thread that loses the race frees its own pose, which the registry never tracks.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FConcurrentGenerationTracksOnePoseTest, "Animation.UAF.ReferencePose.ConcurrentGenerationTracksOnePose", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FConcurrentGenerationTracksOnePoseTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName, ChildBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);

		const int32 NumTrackedReferencePoses = FDataRegistry::Get()->GetNumTrackedReferencePoses();

		constexpr int32 NumThreads = 8;
		TArray<FDataHandle> ReferencePoseHandles;
		ReferencePoseHandles.SetNum(NumThreads);

		{
			// Each thread waits until all threads are ready, so the generations overlap.
			std::atomic<int32> NumReadyThreads = 0;
			TArray<TFuture<void>> Futures;
			for (int32 ThreadIndex = 0; ThreadIndex < NumThreads; ++ThreadIndex)
			{
				Futures.Add(Async(EAsyncExecution::Thread, [SkeletalMesh, ThreadIndex, &NumReadyThreads, &ReferencePoseHandles]()
					{
						NumReadyThreads.fetch_add(1);
						while (NumReadyThreads.load() < NumThreads)
						{
							FPlatformProcess::Yield();
						}

						ReferencePoseHandles[ThreadIndex] = FDataRegistry::Get()->GetOrGenerateReferencePose(SkeletalMesh);
					}));
			}

			for (TFuture<void>& Future : Futures)
			{
				Future.Wait();
			}
		}

		const UE::UAF::FReferencePose* ReferencePose = ReferencePoseHandles[0].GetPtrOrNull<UE::UAF::FReferencePose>();
		UE_RETURN_ON_ERROR(ReferencePose != nullptr, TEXT("Reference pose generation failed"));

		for (int32 ThreadIndex = 1; ThreadIndex < NumThreads; ++ThreadIndex)
		{
			TestTrue(FString::Printf(TEXT("Thread %d gets the cached pose"), ThreadIndex), ReferencePoseHandles[ThreadIndex].GetPtrOrNull<UE::UAF::FReferencePose>() == ReferencePose);
		}

		TestEqual(TEXT("Number of tracked poses with the pose alive"), FDataRegistry::Get()->GetNumTrackedReferencePoses(), NumTrackedReferencePoses + 1);

		FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh);
		ReferencePoseHandles.Empty();

		TestEqual(TEXT("Number of tracked poses after the pose is freed"), FDataRegistry::Get()->GetNumTrackedReferencePoses(), NumTrackedReferencePoses);

		return true;
	}

	// UE-227977: a cached reference pose must follow a change of the skeletal mesh under a running graph.
	// The engine refreshes the required bones of a skeletal mesh component only when the component is registered,
	// so these tests register their components with a world.
	// The components are hidden, so that the fixture mesh, which has no GPU resources, gets no render state.
	class FMeshChangeTestWorld
	{
	public:
		FMeshChangeTestWorld()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false, TEXT("UAFReferencePoseMeshChangeTest"));
		}

		~FMeshChangeTestWorld()
		{
			for (USkeletalMeshComponent* SkeletalMeshComponent : SkeletalMeshComponents)
			{
				if (SkeletalMeshComponent->IsRegistered())
				{
					SkeletalMeshComponent->UnregisterComponent();
				}
				FDataRegistry::Get()->RemoveReferencePose(SkeletalMeshComponent);
			}

			if (World != nullptr)
			{
				World->DestroyWorld(false);
			}
		}

		bool IsValid() const
		{
			return World != nullptr;
		}

		USkeletalMeshComponent* CreateRegisteredComponent(USkeletalMesh* InSkeletalMesh)
		{
			USkeletalMeshComponent* SkeletalMeshComponent = NewObject<USkeletalMeshComponent>(World);
			SkeletalMeshComponent->SetVisibility(false);
			SkeletalMeshComponent->SetSkeletalMeshAsset(InSkeletalMesh);
			SkeletalMeshComponent->RegisterComponentWithWorld(World);
			SkeletalMeshComponents.Add(SkeletalMeshComponent);
			return SkeletalMeshComponent;
		}

	private:
		UWorld* World = nullptr;
		TArray<USkeletalMeshComponent*> SkeletalMeshComponents;
	};

	// Sets the required bones of LOD0 of a fixture mesh, as a rebuild of the mesh does.
	static void SetLOD0RequiredBones(USkeletalMesh* InSkeletalMesh, TConstArrayView<FBoneIndexType> InRequiredBones)
	{
		InSkeletalMesh->GetResourceForRendering()->LODRenderData[0].RequiredBones = InRequiredBones;
	}

	// Runs the notifications that USkeletalMesh::PostEditChangeProperty sends after it rebuilds the mesh.
	// The fixture mesh has no source model, so the test changes the built data itself and does not call Build.
	// The registry update runs before actors tick, so the test runs it too.
	static void NotifyMeshRebuilt(USkeletalMesh* InSkeletalMesh)
	{
		{
			FScopedSkeletalMeshReregisterContexts ReregisterContext(InSkeletalMesh);
		}

		FPropertyChangedEvent PropertyChangedEvent(nullptr);
		FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(InSkeletalMesh, PropertyChangedEvent);

		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();
	}

	// UE-227977 repro: SetSkeletalMesh on the component changes the mesh.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FComponentPoseAfterMeshSwapTest, "Animation.UAF.ReferencePose.ComponentPoseAfterMeshSwap", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FComponentPoseAfterMeshSwapTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));
		const FName LeafBoneName(TEXT("Leaf"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName, ChildBoneName, LeafBoneName });
		USkeletalMesh* FirstSkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		FirstSkeletalMesh->SetSkeleton(Skeleton);
		USkeletalMesh* SecondSkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName, LeafBoneName });
		SecondSkeletalMesh->SetSkeleton(Skeleton);

		FMeshChangeTestWorld TestWorld;
		UE_RETURN_ON_ERROR(TestWorld.IsValid(), TEXT("Failed to create the test world"));
		USkeletalMeshComponent* SkeletalMeshComponent = TestWorld.CreateRegisteredComponent(FirstSkeletalMesh);
		UE_RETURN_ON_ERROR(SkeletalMeshComponent->IsRegistered(), TEXT("Failed to register the component"));

		FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMeshComponent);
		UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));
		UE_RETURN_ON_ERROR(ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetSkeletalMeshAsset() == FirstSkeletalMesh, TEXT("Expected the pose of the first mesh"));

		SkeletalMeshComponent->SetSkeletalMesh(SecondSkeletalMesh);
		FDataRegistry::Get()->UpdateReferencePosesOfChangedSkeletons();

		FDataHandle NewReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMeshComponent);
		UE_RETURN_ON_ERROR(NewReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed after the mesh swap"));
		const UE::UAF::FReferencePose& NewReferencePose = NewReferencePoseHandle.GetRef<UE::UAF::FReferencePose>();
		TestTrue(TEXT("The registry returns a pose of the new mesh"), NewReferencePose.GetSkeletalMeshAsset() == SecondSkeletalMesh);
		TestEqual(TEXT("Number of LOD0 bones of the pose after the mesh swap"), NewReferencePose.GetNumBonesForLOD(0), 3);

		return true;
	}

	// UE-227977 repro: a change of the LOD bones of the mesh, for a pose cached for a component.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FComponentPoseAfterMeshLODBonesChangeTest, "Animation.UAF.ReferencePose.ComponentPoseAfterMeshLODBonesChange", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FComponentPoseAfterMeshLODBonesChangeTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));
		const FName LeafBoneName(TEXT("Leaf"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName, ChildBoneName, LeafBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName, LeafBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);

		FMeshChangeTestWorld TestWorld;
		UE_RETURN_ON_ERROR(TestWorld.IsValid(), TEXT("Failed to create the test world"));
		USkeletalMeshComponent* SkeletalMeshComponent = TestWorld.CreateRegisteredComponent(SkeletalMesh);
		UE_RETURN_ON_ERROR(SkeletalMeshComponent->IsRegistered(), TEXT("Failed to register the component"));

		FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMeshComponent);
		UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));
		UE_RETURN_ON_ERROR(ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetNumBonesForLOD(0) == 3, TEXT("Expected 3 LOD0 bones before the change"));

		// A bone reduction removes the leaf bone from LOD0.
		SetLOD0RequiredBones(SkeletalMesh, { 0, 1 });
		NotifyMeshRebuilt(SkeletalMesh);

		FDataHandle NewReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMeshComponent);
		UE_RETURN_ON_ERROR(NewReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed after the change"));
		TestEqual(TEXT("Number of LOD0 bones of the component pose after the LOD bones change"), NewReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetNumBonesForLOD(0), 2);

		return true;
	}

	// UE-227977 repro: a change of the LOD bones of the mesh, for a pose cached for the mesh.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeshPoseAfterMeshLODBonesChangeTest, "Animation.UAF.ReferencePose.MeshPoseAfterMeshLODBonesChange", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FMeshPoseAfterMeshLODBonesChangeTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));
		const FName LeafBoneName(TEXT("Leaf"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName, ChildBoneName, LeafBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName, LeafBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh); };

		FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMesh);
		UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));
		UE_RETURN_ON_ERROR(ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetNumBonesForLOD(0) == 3, TEXT("Expected 3 LOD0 bones before the change"));

		// A bone reduction removes the leaf bone from LOD0.
		SetLOD0RequiredBones(SkeletalMesh, { 0, 1 });
		NotifyMeshRebuilt(SkeletalMesh);

		FDataHandle NewReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMesh);
		UE_RETURN_ON_ERROR(NewReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed after the change"));
		TestEqual(TEXT("Number of LOD0 bones of the mesh pose after the LOD bones change"), NewReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetNumBonesForLOD(0), 2);

		return true;
	}

	// UE-227977 repro: a reimport removes a bone from the mesh. The skeleton keeps the bone, so its hierarchy does not change.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeshPoseAfterMeshBoneRemovedTest, "Animation.UAF.ReferencePose.MeshPoseAfterMeshBoneRemoved", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FMeshPoseAfterMeshBoneRemovedTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));
		const FName LeafBoneName(TEXT("Leaf"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName, ChildBoneName, LeafBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName, LeafBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh); };

		FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMesh);
		UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));
		UE_RETURN_ON_ERROR(ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetNumBonesForLOD(0) == 3, TEXT("Expected 3 LOD0 bones before the change"));

		const FGuid SkeletonGuid = Skeleton->GetGuid();
		{
			FReferenceSkeletonModifier RefSkeletonModifier(SkeletalMesh->GetRefSkeleton(), nullptr);
			RefSkeletonModifier.Remove(LeafBoneName, true);
		}
		UE_RETURN_ON_ERROR(SkeletalMesh->GetRefSkeleton().GetNum() == 2, TEXT("Expected the mesh to lose the leaf bone"));
		SetLOD0RequiredBones(SkeletalMesh, { 0, 1 });
		NotifyMeshRebuilt(SkeletalMesh);
		UE_RETURN_ON_ERROR(Skeleton->GetGuid() == SkeletonGuid, TEXT("Expected no skeleton hierarchy change"));

		FDataHandle NewReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMesh);
		UE_RETURN_ON_ERROR(NewReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed after the change"));
		TestEqual(TEXT("Number of LOD0 bones of the mesh pose after the mesh lost a bone"), NewReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetNumBonesForLOD(0), 2);

		return true;
	}

	// A generation fails while the mesh has no render data, and the registry caches a pose with no mesh.
	// An unregistered component gets no re-register when the mesh finishes building, so the registry must find its pose by the mesh of the component.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUnregisteredComponentPoseAfterMeshBuiltTest, "Animation.UAF.ReferencePose.UnregisteredComponentPoseAfterMeshBuilt", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FUnregisteredComponentPoseAfterMeshBuiltTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName, ChildBoneName });
		constexpr bool bParentToRoot = false;
		constexpr bool bAddRenderData = false;
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName }, bParentToRoot, bAddRenderData);
		SkeletalMesh->SetSkeleton(Skeleton);

		USkeletalMeshComponent* SkeletalMeshComponent = NewObject<USkeletalMeshComponent>(GetTransientPackage());
		SkeletalMeshComponent->SetSkeletalMeshAsset(SkeletalMesh);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SkeletalMeshComponent); };

		AddExpectedMessagePlain(TEXT("No SkeletalMeshRenderData"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
		FDataHandle ReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMeshComponent);
		UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Expected the registry to cache a pose after a failed generation"));
		UE_RETURN_ON_ERROR(!ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().IsValid(), TEXT("Expected the generation to fail without render data"));
		UE_RETURN_ON_ERROR(ReferencePoseHandle.GetRef<UE::UAF::FReferencePose>().GetSkeletalMeshAsset() == nullptr, TEXT("Expected the failed pose to have no mesh"));

		AddRenderData(SkeletalMesh);
		NotifyMeshRebuilt(SkeletalMesh);

		FDataHandle NewReferencePoseHandle = GetOrGenerateReferencePoseOffGameThread(SkeletalMeshComponent);
		UE_RETURN_ON_ERROR(NewReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed after the build"));
		const UE::UAF::FReferencePose& NewReferencePose = NewReferencePoseHandle.GetRef<UE::UAF::FReferencePose>();
		TestTrue(TEXT("The registry generates a valid pose after the mesh is built"), NewReferencePose.IsValid());
		TestEqual(TEXT("Number of LOD0 bones of the pose after the mesh is built"), NewReferencePose.GetNumBonesForLOD(0), 2);

		return true;
	}

	// Sends a mesh change from the hierarchy change delegate of a skeleton.
	struct FMeshChangeOnSkeletonHierarchyChange
	{
		void OnSkeletonHierarchyChanged()
		{
			++NumMeshChanges;
			FPropertyChangedEvent PropertyChangedEvent(nullptr);
			FCoreUObjectDelegates::OnObjectPropertyChanged.Broadcast(SkeletalMesh, PropertyChangedEvent);
		}

		USkeletalMesh* SkeletalMesh = nullptr;
		int32 NumMeshChanges = 0;
	};

	// A mesh change during a generation can leave a pose built from the old mesh data, so the registry must not cache that pose.
	// On the game thread, the generation merges the missing mesh bone into the skeleton, and the skeleton broadcasts its hierarchy change during the generation.
	// The test sends the mesh change from that broadcast, so the change occurs after the generation starts and before the registry caches the pose.
	IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeshPoseNotCachedAfterMeshChangeDuringGenerationTest, "Animation.UAF.ReferencePose.MeshPoseNotCachedAfterMeshChangeDuringGeneration", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

	bool FMeshPoseNotCachedAfterMeshChangeDuringGenerationTest::RunTest(const FString& InParameters)
	{
		ON_SCOPE_EXIT{ FUtils::CleanupAfterTests(); };

		const FName RootBoneName(TEXT("Root"));
		const FName ChildBoneName(TEXT("Child"));

		USkeleton* Skeleton = CreateSkeleton({ RootBoneName });
		USkeletalMesh* SkeletalMesh = CreateSkeletalMesh({ RootBoneName, ChildBoneName });
		SkeletalMesh->SetSkeleton(Skeleton);
		ON_SCOPE_EXIT{ FDataRegistry::Get()->RemoveReferencePose(SkeletalMesh); };

		FMeshChangeOnSkeletonHierarchyChange MeshChange;
		MeshChange.SkeletalMesh = SkeletalMesh;
		Skeleton->RegisterOnSkeletonHierarchyChanged(USkeleton::FOnSkeletonHierarchyChanged::CreateRaw(&MeshChange, &FMeshChangeOnSkeletonHierarchyChange::OnSkeletonHierarchyChanged));
		ON_SCOPE_EXIT{ Skeleton->UnregisterOnSkeletonHierarchyChanged(&MeshChange); };

		UE_RETURN_ON_ERROR(IsInGameThread(), TEXT("Expected the test to run on the game thread"));
		FDataHandle ReferencePoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(SkeletalMesh);
		UE_RETURN_ON_ERROR(ReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed"));
		UE_RETURN_ON_ERROR(MeshChange.NumMeshChanges == 1, TEXT("Expected one mesh change during the generation"));

		FDataHandle NextReferencePoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(SkeletalMesh);
		UE_RETURN_ON_ERROR(NextReferencePoseHandle.IsValid(), TEXT("Reference pose generation failed after the mesh change"));
		TestTrue(TEXT("The registry does not cache a pose generated across a mesh change"), NextReferencePoseHandle.GetPtr<UE::UAF::FReferencePose>() != ReferencePoseHandle.GetPtr<UE::UAF::FReferencePose>());

		FDataHandle CachedReferencePoseHandle = FDataRegistry::Get()->GetOrGenerateReferencePose(SkeletalMesh);
		TestTrue(TEXT("The registry caches the pose of the next generation"), CachedReferencePoseHandle.GetPtr<UE::UAF::FReferencePose>() == NextReferencePoseHandle.GetPtr<UE::UAF::FReferencePose>());
		TestEqual(TEXT("Number of mesh changes after the next generations"), MeshChange.NumMeshChanges, 1);

		return true;
	}
}

#endif // WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
