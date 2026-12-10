// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CoreMinimal.h"
#include "TestHarness.h"

#include "Engine/SkeletalMesh.h"
#include "Graph/UAFSystemOutputComponent.h"
#include "ISystemOutputAdapter.h"
#include "ReferencePose.h"
#include "Tests/EnsureScope.h"
#include "UAF/ValueRuntime/IVirtualValueBundle.h"
#include "UAF/ValueRuntime/ValueBundle.h"

#include <catch2/catch_test_macros.hpp>

// Regression coverage for UE-395854.
//
// WriteOutput advances the write serial number before it writes the pose, and both of its write paths can leave a
// pose that was never prepared untouched. The readers gated only on the serial number, so they handed out a pose
// with a null RefPose, and the skinned mesh entity asserted in FLODPose::GetRefPose on level start.

namespace UE::UAF::Tests
{

struct FUAFSystemOutputComponentTests
{
	static void WriteOutput(FUAFSystemOutputComponent& InComponent, const FUAFValueBundle& InValue)
	{
		InComponent.WriteOutput(InValue);
	}

	static void SetPoseReferencePose(FUAFSystemOutputComponent& InComponent, const FReferencePose& InReferencePose)
	{
		InComponent.Pose.LODPose.RefPose = &InReferencePose;
	}

	// Binds after the write: WriteOutput signals a bound adapter through the owning module instance, which these tests do not have
	static void BindForRender(FUAFSystemOutputComponent& InComponent, USkeletalMesh* InMesh, ISystemOutputAdapter& InAdapter)
	{
		InComponent.Mesh = InMesh;
		InComponent.SystemOutputAdapter = &InAdapter;
	}

	// What a reader returned and what its callback received
	struct FReadResult
	{
		bool bWasRead = false;
		int32 NumCallbacks = 0;
		const FReferencePose* ReadReferencePose = nullptr;
	};

	static FReadResult ReadOutput(const FUAFSystemOutputComponent& InComponent)
	{
		FReadResult Result;
		Result.bWasRead = InComponent.ReadOutput(0, [&Result](uint32 InSerialNumber, const FAnimNextGraphLODPose& InPose, const FAnimNextGraphReferencePose& InRefPose)
		{
			++Result.NumCallbacks;
			Result.ReadReferencePose = InPose.LODPose.RefPose;
		});
		return Result;
	}

	static FReadResult GenerateRenderData(const FUAFSystemOutputComponent& InComponent)
	{
		FReadResult Result;
		Result.bWasRead = InComponent.GenerateRenderData(0, [&Result](uint32 InSerialNumber, const FAnimNextGraphLODPose& InPose, const FAnimNextGraphReferencePose& InRefPose)
		{
			++Result.NumCallbacks;
			Result.ReadReferencePose = InPose.LODPose.RefPose;
		});
		return Result;
	}
};

namespace Private
{

// Supplies a fixed mesh and ignores the write signals
class FTestSystemOutputAdapter : public ISystemOutputAdapter
{
public:
	explicit FTestSystemOutputAdapter(USkeletalMesh* InMesh)
		: Mesh(InMesh)
	{
	}

private:
	virtual FInputData GetInputData() const override
	{
		return FInputData(Mesh, 0);
	}

	virtual void SignalOutputWritten(const FModuleTaskContext& InContext) override
	{
	}

	virtual void SignalOutputFinalized(const FModuleTaskContext& InContext) override
	{
	}

	USkeletalMesh* Mesh = nullptr;
};

// A LOD pose bundle whose pose has no reference pose, so the remap path has nothing to remap from
class FTestUnpreparedLODPoseBundle : public IVirtualValueBundle
{
public:
	virtual const FAnimNextGraphLODPose* GetLODPose() const override
	{
		return &Pose;
	}

	FAnimNextGraphLODPose Pose;
};

// Writes the bundle, then checks that neither reader hands out the resulting pose
void RequireUnwrittenPoseIsNotRead(const FUAFValueBundle& InValue)
{
	FUAFSystemOutputComponent Component;
	FUAFSystemOutputComponentTests::WriteOutput(Component, InValue);

	const FUAFSystemOutputComponentTests::FReadResult OutputResult = FUAFSystemOutputComponentTests::ReadOutput(Component);
	CHECK_FALSE(OutputResult.bWasRead);
	CHECK(OutputResult.NumCallbacks == 0);

	USkeletalMesh* Mesh = NewObject<USkeletalMesh>(GetTransientPackage());
	REQUIRE(Mesh != nullptr);
	FTestSystemOutputAdapter Adapter(Mesh);
	FUAFSystemOutputComponentTests::BindForRender(Component, Mesh, Adapter);

	const FUAFSystemOutputComponentTests::FReadResult RenderResult = FUAFSystemOutputComponentTests::GenerateRenderData(Component);
	CHECK_FALSE(RenderResult.bWasRead);
	CHECK(RenderResult.NumCallbacks == 0);
}

} // namespace Private

TEST_CASE("FUAFSystemOutputComponent.RefPoseWriteToUnpreparedPoseIsNotRead", "[UAF][unit][MustPass]")
{
	// An empty bundle is a reference pose
	FUAFValueBundle RefPoseValue;
	REQUIRE(RefPoseValue.IsRefPose());

	Private::RequireUnwrittenPoseIsNotRead(RefPoseValue);
}

TEST_CASE("FUAFSystemOutputComponent.RemapWithoutReferencePoseIsNotRead", "[UAF][unit][MustPass]")
{
	FUAFValueBundle LODPoseValue;
	LODPoseValue.SetAs<Private::FTestUnpreparedLODPoseBundle>();
	REQUIRE_FALSE(LODPoseValue.IsRefPose());

	Private::RequireUnwrittenPoseIsNotRead(LODPoseValue);
}

TEST_CASE("FUAFSystemOutputComponent.ValidPoseIsRead", "[UAF][unit][MustPass]")
{
	FReferencePose ReferencePose;
	ReferencePose.ReferenceLocalTransforms.SetNum(1);
	REQUIRE(ReferencePose.IsValid());

	// The guard must still let through a pose that has a valid reference pose
	FUAFSystemOutputComponent Component;
	FUAFSystemOutputComponentTests::SetPoseReferencePose(Component, ReferencePose);
	FUAFSystemOutputComponentTests::WriteOutput(Component, FUAFValueBundle());

	const FUAFSystemOutputComponentTests::FReadResult OutputResult = FUAFSystemOutputComponentTests::ReadOutput(Component);
	CHECK(OutputResult.bWasRead);
	CHECK(OutputResult.NumCallbacks == 1);
	CHECK(OutputResult.ReadReferencePose == &ReferencePose);

	USkeletalMesh* Mesh = NewObject<USkeletalMesh>(GetTransientPackage());
	REQUIRE(Mesh != nullptr);
	Private::FTestSystemOutputAdapter Adapter(Mesh);
	FUAFSystemOutputComponentTests::BindForRender(Component, Mesh, Adapter);

	const FUAFSystemOutputComponentTests::FReadResult RenderResult = FUAFSystemOutputComponentTests::GenerateRenderData(Component);
	CHECK(RenderResult.bWasRead);
	CHECK(RenderResult.NumCallbacks == 1);
	CHECK(RenderResult.ReadReferencePose == &ReferencePose);
}

// Regression coverage for UE-404567: a UAF component can register before its skeletal mesh is assigned, and the
// system still writes a pose. That is a valid state, so producing no render data must not ensure.
TEST_CASE("FUAFSystemOutputComponent.NoMeshIsNotRenderedAndDoesNotEnsure", "[UAF][unit][MustPass]")
{
	FReferencePose ReferencePose;
	ReferencePose.ReferenceLocalTransforms.SetNum(1);
	REQUIRE(ReferencePose.IsValid());

	FUAFSystemOutputComponent Component;
	FUAFSystemOutputComponentTests::SetPoseReferencePose(Component, ReferencePose);
	FUAFSystemOutputComponentTests::WriteOutput(Component, FUAFValueBundle());

	Private::FTestSystemOutputAdapter Adapter(nullptr);
	FUAFSystemOutputComponentTests::BindForRender(Component, nullptr, Adapter);

	FEnsureScope EnsureScope;
	const FUAFSystemOutputComponentTests::FReadResult RenderResult = FUAFSystemOutputComponentTests::GenerateRenderData(Component);
	CHECK_FALSE(RenderResult.bWasRead);
	CHECK(RenderResult.NumCallbacks == 0);
	CHECK(EnsureScope.GetCount() == 0);
}

} // namespace UE::UAF::Tests
