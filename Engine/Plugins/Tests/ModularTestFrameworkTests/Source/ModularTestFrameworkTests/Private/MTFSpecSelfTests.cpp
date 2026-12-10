// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFSpecSelfTests.h"

#include "E2E/E2EAcceptanceTests.h"
#include "E2E/MTFBuiltInOps.h"
#include "E2E/MTFEnv.h"
#include "E2E/MTFRoles.h"
#include "GameFramework/DefaultPawn.h"
#include "ModularTestSuite.h"
#include "UObject/Package.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MTFSpecSelfTests)

bool USpecSelfTestFixture::ShouldRunByDefault_Implementation() const
{
	return false;
}

void USpecSelfTestFixture::Define()
{
	Describe(TEXT("OuterGroup"), [this]()
	{
		BeforeEach([this]()
		{
			ExecutionTrace.Add(TEXT("Outer.Before"));
		});

		AfterEach([this]()
		{
			ExecutionTrace.Add(TEXT("Outer.After"));
		});

		Describe(TEXT("InnerGroup"), [this]()
		{
			BeforeEach([this]()
			{
				ExecutionTrace.Add(TEXT("Inner.Before"));
			});

			AfterEach([this]()
			{
				ExecutionTrace.Add(TEXT("Inner.After"));
			});

			It(TEXT("DeepTest"), [this]()
			{
				ExecutionTrace.Add(TEXT("DeepTest.Body"));
			});
		});

		It(TEXT("ShallowTest"), [this]()
		{
			ExecutionTrace.Add(TEXT("ShallowTest.Body"));
		});
	});

	Describe(TEXT("SiblingGroup"), [this]()
	{
		It(TEXT("SiblingTest"), [this]()
		{
			ExecutionTrace.Add(TEXT("SiblingTest.Body"));
		});
	});
}

void UMTFSpecTest_DiscoveryEnumeratesAllPaths::RunTest_Implementation(UModularTestSuite* Suite)
{
	USpecSelfTestFixture* Fixture = NewObject<USpecSelfTestFixture>(GetTransientPackage());
	TArray<FString> DiscoveredPaths;
	Fixture->EnumerateTestPaths(DiscoveredPaths);

	TEST_ASSERT_EQUAL_INT(TEXT("EnumerateTestPaths returns three paths"), DiscoveredPaths.Num(), 3);
	TEST_ASSERT_EQUAL_STRING(TEXT("Path index 0"), DiscoveredPaths[0], TEXT("OuterGroup.InnerGroup.DeepTest"));
	TEST_ASSERT_EQUAL_STRING(TEXT("Path index 1"), DiscoveredPaths[1], TEXT("OuterGroup.ShallowTest"));
	TEST_ASSERT_EQUAL_STRING(TEXT("Path index 2"), DiscoveredPaths[2], TEXT("SiblingGroup.SiblingTest"));
}

void UMTFSpecTest_BeforeEachAndAfterEachOrder::RunTest_Implementation(UModularTestSuite* Suite)
{
	USpecSelfTestFixture* Fixture = NewObject<USpecSelfTestFixture>(GetTransientPackage());
	Fixture->ExecutionTrace.Reset();
	Fixture->RunPath(TEXT("OuterGroup.InnerGroup.DeepTest"));

	TEST_ASSERT_EQUAL_INT(TEXT("Trace count for nested test"), Fixture->ExecutionTrace.Num(), 5);
	TEST_ASSERT_EQUAL_STRING(TEXT("Outer Before runs first"), Fixture->ExecutionTrace[0], TEXT("Outer.Before"));
	TEST_ASSERT_EQUAL_STRING(TEXT("Inner Before runs after Outer Before"), Fixture->ExecutionTrace[1], TEXT("Inner.Before"));
	TEST_ASSERT_EQUAL_STRING(TEXT("Body runs after BeforeEach chain"), Fixture->ExecutionTrace[2], TEXT("DeepTest.Body"));
	TEST_ASSERT_EQUAL_STRING(TEXT("Inner After runs before Outer After"), Fixture->ExecutionTrace[3], TEXT("Inner.After"));
	TEST_ASSERT_EQUAL_STRING(TEXT("Outer After runs last"), Fixture->ExecutionTrace[4], TEXT("Outer.After"));
}

void UMTFSpecTest_ScopePoppingDoesNotLeak::RunTest_Implementation(UModularTestSuite* Suite)
{
	USpecSelfTestFixture* Fixture = NewObject<USpecSelfTestFixture>(GetTransientPackage());
	Fixture->ExecutionTrace.Reset();
	Fixture->RunPath(TEXT("SiblingGroup.SiblingTest"));

	TEST_ASSERT_EQUAL_INT(TEXT("Sibling test trace contains only the body, not the parent's BeforeEach"), Fixture->ExecutionTrace.Num(), 1);
	TEST_ASSERT_EQUAL_STRING(TEXT("Only SiblingTest body ran"), Fixture->ExecutionTrace[0], TEXT("SiblingTest.Body"));
}

void UMTFSpecTest_ReentrantDefineIsDeterministic::RunTest_Implementation(UModularTestSuite* Suite)
{
	USpecSelfTestFixture* Fixture = NewObject<USpecSelfTestFixture>(GetTransientPackage());

	TArray<FString> FirstPaths;
	Fixture->EnumerateTestPaths(FirstPaths);

	TArray<FString> SecondPaths;
	Fixture->EnumerateTestPaths(SecondPaths);

	TEST_REQUIRE_EQUAL_INT(TEXT("Path counts match between calls"), FirstPaths.Num(), SecondPaths.Num());
	for (int32 PathIndex = 0; PathIndex < FirstPaths.Num(); ++PathIndex)
	{
		TEST_ASSERT_EQUAL_STRING(TEXT("Path byte-identical between calls"), FirstPaths[PathIndex], SecondPaths[PathIndex]);
	}
}

void UMTFSpecTest_StateResetBetweenDispatches::RunTest_Implementation(UModularTestSuite* Suite)
{
	USpecSelfTestFixture* Fixture = NewObject<USpecSelfTestFixture>(GetTransientPackage());

	Fixture->ExecutionTrace.Reset();
	Fixture->RunPath(TEXT("OuterGroup.InnerGroup.DeepTest"));
	const int32 FirstCount = Fixture->ExecutionTrace.Num();

	Fixture->ExecutionTrace.Reset();
	Fixture->RunPath(TEXT("SiblingGroup.SiblingTest"));
	const int32 SecondCount = Fixture->ExecutionTrace.Num();

	TEST_ASSERT_EQUAL_INT(TEXT("Nested It hits both Before/After pairs plus body"), FirstCount, 5);
	TEST_ASSERT_EQUAL_INT(TEXT("Sibling It in fresh Describe block hits body only"), SecondCount, 1);
}

bool USpecMultiBeforeFixture::ShouldRunByDefault_Implementation() const
{
	return false;
}

void USpecMultiBeforeFixture::Define()
{
	Describe(TEXT("MultiHooks"), [this]()
	{
		BeforeEach([this]()
		{
			ExecutionTrace.Add(TEXT("Before1"));
		});

		BeforeEach([this]()
		{
			ExecutionTrace.Add(TEXT("Before2"));
		});

		AfterEach([this]()
		{
			ExecutionTrace.Add(TEXT("After1"));
		});

		AfterEach([this]()
		{
			ExecutionTrace.Add(TEXT("After2"));
		});

		It(TEXT("InsideMulti"), [this]()
		{
			ExecutionTrace.Add(TEXT("Body.Inside"));
		});
	});

	Describe(TEXT("Sibling"), [this]()
	{
		It(TEXT("OutsideMulti"), [this]()
		{
			ExecutionTrace.Add(TEXT("Body.Outside"));
		});
	});
}

void UMTFSpecTest_MultipleBeforeEachInOneDescribe::RunTest_Implementation(UModularTestSuite* Suite)
{
	USpecMultiBeforeFixture* Fixture = NewObject<USpecMultiBeforeFixture>(GetTransientPackage());

	Fixture->ExecutionTrace.Reset();
	Fixture->RunPath(TEXT("MultiHooks.InsideMulti"));

	TEST_REQUIRE_EQUAL_INT(TEXT("Inside It runs both BeforeEach + body + both AfterEach"), Fixture->ExecutionTrace.Num(), 5);
	TEST_ASSERT_EQUAL_STRING(TEXT("Before1 first"), Fixture->ExecutionTrace[0], TEXT("Before1"));
	TEST_ASSERT_EQUAL_STRING(TEXT("Before2 second"), Fixture->ExecutionTrace[1], TEXT("Before2"));
	TEST_ASSERT_EQUAL_STRING(TEXT("Body third"), Fixture->ExecutionTrace[2], TEXT("Body.Inside"));
	TEST_ASSERT_EQUAL_STRING(TEXT("After2 fourth (reverse)"), Fixture->ExecutionTrace[3], TEXT("After2"));
	TEST_ASSERT_EQUAL_STRING(TEXT("After1 fifth (reverse)"), Fixture->ExecutionTrace[4], TEXT("After1"));

	Fixture->ExecutionTrace.Reset();
	Fixture->RunPath(TEXT("Sibling.OutsideMulti"));

	TEST_ASSERT_EQUAL_INT(TEXT("Sibling It runs body only -- multi-BeforeEach did not leak"), Fixture->ExecutionTrace.Num(), 1);
	TEST_ASSERT_EQUAL_STRING(TEXT("Only sibling body ran"), Fixture->ExecutionTrace[0], TEXT("Body.Outside"));
}

void USpecPipelineFixture::Define()
{
	Describe(TEXT("ExecutorPipeline"), [this]()
	{
		It(TEXT("DispatchesItBody"), [this]()
		{
			TEST_ASSERT_TRUE(TEXT("It body executed via executor RunTest phase"), true);
		});

		// Its dispatch in path-sorted order, so this name must sort before the leak check below.
		It(TEXT("MarkSkippedRequestsSkipOnThisDispatch"), [this]()
		{
			bSkipRequestItDispatched = true;
			MarkSkipped(TEXT("mid-run skip request from a spec It"));

			TEST_ASSERT_TRUE(TEXT("MarkSkipped recorded the request on this dispatch"), IsSkipRequested());
			TEST_ASSERT_EQUAL_STRING(TEXT("Skip reason recorded"), GetSkipReason(), TEXT("mid-run skip request from a spec It"));
		});

		It(TEXT("NextItDoesNotInheritTheSkipRequest"), [this]()
		{
			TEST_REQUIRE_TRUE(TEXT("The It that requests a skip dispatched before this one"), bSkipRequestItDispatched);

			TEST_ASSERT_FALSE(TEXT("Skip request did not leak from the previous It"), IsSkipRequested());
			TEST_ASSERT_TRUE(TEXT("Skip reason did not leak from the previous It"), GetSkipReason().IsEmpty());
		});
	});
}

TSubclassOf<UModularTestSuite> USpecExample::GetTestSuite_Implementation() const
{
	return UMTFAcc_Suite::StaticClass();
}

void USpecExample::Define()
{
	Describe(TEXT("SpawnReplicate"), [this]()
	{
		It(TEXT("ServerSpawnsAndReplicates"), [this]()
		{
			UMTFEnv* CurEnv = Env();
			UMTFServerRole* Server = CurEnv->GetServer();
			UMTFClientRole* Client = CurEnv->GetClient(0);

			UMTFBuiltInServerOps* ServerOps = Server->GetOps<UMTFBuiltInServerOps>();
			UMTFBuiltInClientOps* ClientOps = Client->GetOps<UMTFBuiltInClientOps>();
			TEST_REQUIRE_VALID(TEXT("Built-in server ops"), ServerOps);
			TEST_REQUIRE_VALID(TEXT("Built-in client ops"), ClientOps);

			const FVector SpawnLoc(100.0f, 200.0f, 300.0f);
			FActorHandle Pawn = ServerOps->SpawnActor(ADefaultPawn::StaticClass(), FTransform(SpawnLoc));
			TEST_REQUIRE_TRUE(TEXT("Server pawn handle valid"), Pawn.IsValid());

			const bool bReplicated = CurEnv->TickUntil(TEXT("pawn replicated to client"), [ClientOps, Pawn]()
			{
				return ClientOps->HasReplicated(Pawn);
			});

			TEST_ASSERT_TRUE(TEXT("Pawn replicated to client"), bReplicated);
		});

		It(TEXT("CustomServerOpInspectsActor"), [this]()
		{
			UMTFEnv* CurEnv = Env();
			UMTFServerRole* Server = CurEnv->GetServer();

			UMTFBuiltInServerOps* ServerOps = Server->GetOps<UMTFBuiltInServerOps>();
			UMTFAcc_ServerOps* CustomOps = Server->GetOps<UMTFAcc_ServerOps>();
			TEST_REQUIRE_VALID(TEXT("Built-in server ops"), ServerOps);
			TEST_REQUIRE_VALID(TEXT("Custom server ops"), CustomOps);

			const FVector SpawnLoc(50.0f, 60.0f, 70.0f);
			FActorHandle Pawn = ServerOps->SpawnActor(ADefaultPawn::StaticClass(), FTransform(SpawnLoc));
			TEST_REQUIRE_TRUE(TEXT("Server pawn handle valid"), Pawn.IsValid());

			const FMTFAcc_InspectActorResult Result = CustomOps->InspectActor(Pawn);

			TEST_ASSERT_TRUE(TEXT("Inspect resolved handle"), Result.bResolved);
			TEST_ASSERT_EQUAL_FLOAT(TEXT("Inspected X location"), Result.Location.X, SpawnLoc.X);
			TEST_ASSERT_EQUAL_FLOAT(TEXT("Inspected Y location"), Result.Location.Y, SpawnLoc.Y);
			TEST_ASSERT_EQUAL_FLOAT(TEXT("Inspected Z location"), Result.Location.Z, SpawnLoc.Z);
		});
	});
}
