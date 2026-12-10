// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MuT/DeterministicRequests.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Containers/Array.h"
#include "Containers/Map.h"
#include "Curves/RichCurve.h"
#include "HAL/UnrealMemory.h"
#include "MuR/Model.h"
#include "MuR/PassthroughObject.h"
#include "MuR/Serialisation.h"
#include "MuT/ASTOpReferenceResource.h"
#include "Misc/AutomationTest.h"
#include "Misc/Optional.h"
#include "Templates/SharedPointer.h"
#include "Tasks/Task.h"

/**
 * The tests run entirely on the calling thread. Work is launched as inline tasks behind gate events, and the test opens the
 * gates in a scripted order: completion order is controlled explicitly instead of relying on thread timing. Each scenario
 * runs with the gates open from the start (serial: every task runs when launched), opened in reverse, and opened in a fixed
 * shuffled order, and must give the same result every time.
 */
namespace UE::Mutable::Private::DeterministicRequestsTests
{
namespace
{
	enum class EGateOrder : uint8
	{
		Serial,
		Reverse,
		Shuffled,
	};

	constexpr EGateOrder AllGateOrders[] = { EGateOrder::Serial, EGateOrder::Reverse, EGateOrder::Shuffled };

	/** Task events standing in for "the moment each task gets to run". */
	class FGates
	{
	public:
		FGates(int32 Num, EGateOrder InOrder)
			: Order(InOrder)
		{
			check(Num <= int32(UE_ARRAY_COUNT(ShuffledOrder)));
			for (int32 Index = 0; Index < Num; ++Index)
			{
				Events.Emplace(TEXT("DeterministicRequestsTestGate"));
			}

			if (Order == EGateOrder::Serial)
			{
				OpenAll();
			}
		}

		/** Open every gate, so no task is left waiting on data owned by the test. */
		~FGates()
		{
			OpenAll();
		}

		void Open()
		{
			if (Order == EGateOrder::Reverse)
			{
				for (int32 Index = Events.Num() - 1; Index >= 0; --Index)
				{
					Events[Index].Trigger();
				}
			}
			else if (Order == EGateOrder::Shuffled)
			{
				for (const int32 Index : ShuffledOrder)
				{
					if (Index < Events.Num())
					{
						Events[Index].Trigger();
					}
				}
			}
		}

		TArray<UE::Tasks::FTaskEvent> Events;

	private:
		void OpenAll()
		{
			for (UE::Tasks::FTaskEvent& Event : Events)
			{
				Event.Trigger();
			}
		}

		static constexpr int32 ShuffledOrder[] = { 5, 2, 8, 7, 0, 3, 6, 1, 4 };

		EGateOrder Order;
	};

	/** Runs Body on the thread that completes its last prerequisite, without involving worker threads. */
	template<typename BodyType, typename PrerequisitesType>
	UE::Tasks::FTask LaunchInline(BodyType&& Body, const PrerequisitesType& Prerequisites)
	{
		return UE::Tasks::Launch(TEXT("DeterministicRequestsTest"), Forward<BodyType>(Body), Prerequisites,
			UE::Tasks::ETaskPriority::Normal, UE::Tasks::EExtendedTaskPriority::Inline);
	}

	bool AreAllCompleted(const TArray<UE::Tasks::FTask>& Tasks)
	{
		for (const UE::Tasks::FTask& Task : Tasks)
		{
			if (!Task.IsCompleted())
			{
				return false;
			}
		}
		return true;
	}

	constexpr int32 RegistryKeys[] = { 1, 2, 1, 1, 2, 1, 2, 2 };
	constexpr int32 NumRegistryRequests = int32(UE_ARRAY_COUNT(RegistryKeys));

	struct FRegistryRun
	{
		TArray<int32> ExecutionOrder;
		TArray<int32> SeenValues;
		TArray<bool> Published;
		bool bAllCompleted = false;

		bool operator==(const FRegistryRun& Other) const = default;
	};

	/** Each request's work reads the value published before it, then tries to publish its own (100 + request index). */
	FRegistryRun RunRegistry(EGateOrder Order)
	{
		TDeterministicRequestRegistry<int32, int32> Registry;

		FRegistryRun Run;
		Run.SeenValues.Init(INDEX_NONE, NumRegistryRequests);
		Run.Published.Init(false, NumRegistryRequests);

		TArray<UE::Tasks::FTask> Works;
		{
			FGates Gates(NumRegistryRequests, Order);
			for (int32 RequestIndex = 0; RequestIndex < NumRegistryRequests; ++RequestIndex)
			{
				const TDeterministicRequestRegistry<int32, int32>::FTicket Ticket = Registry.Request(RegistryKeys[RequestIndex]);

				UE::Tasks::FTask Work = LaunchInline([&Registry, &Run, Ticket, RequestIndex]()
					{
						Run.ExecutionOrder.Add(RequestIndex);
						const TOptional<int32> Seen = Registry.FindPublishedBefore(Ticket.Key, Ticket.RequestIndex);
						Run.SeenValues[RequestIndex] = Seen.IsSet() ? *Seen : INDEX_NONE;
						Run.Published[RequestIndex] = Registry.PublishIfUnset(Ticket.Key, Ticket.RequestIndex, 100 + RequestIndex);
					},
					UE::Tasks::Prerequisites(Gates.Events[RequestIndex], Ticket.Previous));

				Registry.SetWork(Ticket, Work);
				Works.Add(Work);
			}

			Gates.Open();
		}

		Run.bAllCompleted = AreAllCompleted(Works);
		return Run;
	}

	int32 FirstRequestOfKey(int32 Key)
	{
		for (int32 RequestIndex = 0; RequestIndex < NumRegistryRequests; ++RequestIndex)
		{
			if (RegistryKeys[RequestIndex] == Key)
			{
				return RequestIndex;
			}
		}
		return INDEX_NONE;
	}

	constexpr int32 NestedRequestKey = 1;
	constexpr int32 CacheKey = 3;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeterministicRequestsRunInRequestOrderTest,
	"System.Plugins.Mutable.DeterministicRequests.RequestsOfAKeyRunInRequestOrder", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeterministicRequestsRunInRequestOrderTest::RunTest(const FString& Parameters)
{
	const FRegistryRun Serial = RunRegistry(EGateOrder::Serial);
	for (const EGateOrder Order : AllGateOrders)
	{
		const FRegistryRun Run = RunRegistry(Order);
		TestTrue(TEXT("Every request's work completes"), Run.bAllCompleted);
		TestEqual(TEXT("Every request's work ran once"), Run.ExecutionOrder.Num(), NumRegistryRequests);

		// Work of one key runs in request order, however the gates open.
		for (int32 OrderIndex = 0; OrderIndex < Run.ExecutionOrder.Num(); ++OrderIndex)
		{
			for (int32 LaterIndex = OrderIndex + 1; LaterIndex < Run.ExecutionOrder.Num(); ++LaterIndex)
			{
				const int32 Earlier = Run.ExecutionOrder[OrderIndex];
				const int32 Later = Run.ExecutionOrder[LaterIndex];
				if (RegistryKeys[Earlier] == RegistryKeys[Later])
				{
					TestTrue(TEXT("Requests of a key run in request order"), Earlier < Later);
				}
			}
		}

		for (int32 RequestIndex = 0; RequestIndex < NumRegistryRequests; ++RequestIndex)
		{
			const int32 First = FirstRequestOfKey(RegistryKeys[RequestIndex]);
			if (RequestIndex == First)
			{
				TestEqual(TEXT("The first request sees no value"), Run.SeenValues[RequestIndex], int32(INDEX_NONE));
				TestTrue(TEXT("The first request publishes"), Run.Published[RequestIndex]);
			}
			else
			{
				TestEqual(TEXT("A later request sees the first request's value"), Run.SeenValues[RequestIndex], 100 + First);
				TestFalse(TEXT("A later request does not replace the value"), Run.Published[RequestIndex]);
			}
		}

		TestTrue(TEXT("The result matches the serial run"), Run.SeenValues == Serial.SeenValues && Run.Published == Serial.Published);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeterministicRequestsNestedRequestTest,
	"System.Plugins.Mutable.DeterministicRequests.NestedRequestDoesNotWaitOnOpenRequest", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FDeterministicRequestsNestedRequestTest::RunTest(const FString& Parameters)
{
	using FRegistry = TDeterministicRequestRegistry<int32, int32>;

	for (const EGateOrder Order : AllGateOrders)
	{
		FRegistry Registry;
		TArray<int32> ExecutionOrder;
		TArray<UE::Tasks::FTask> Works;

		{
			FGates Gates(4, Order);
			auto LaunchWork = [&Gates, &ExecutionOrder, &Registry](int32 GateIndex, const UE::Tasks::FTask& Previous, const UE::Tasks::FTask& Input)
			{
				return LaunchInline([&ExecutionOrder, &Registry, GateIndex]()
					{
						ExecutionOrder.Add(GateIndex);
						// Gate indices are the works' request indices.
						Registry.PublishIfUnset(NestedRequestKey, uint32(GateIndex), GateIndex);
					},
					UE::Tasks::Prerequisites(Gates.Events[GateIndex], Previous, Input));
			};

			const FRegistry::FTicket Winner = Registry.Request(NestedRequestKey);
			Works.Add(LaunchWork(0, Winner.Previous, UE::Tasks::FTask()));
			Registry.SetWork(Winner, Works.Last());

			// Request 1 stays open while its input issues request 2 for the same key, as when generating a surface's mesh
			// generates another surface. Request 2 must not wait for request 1, whose work needs request 2's result.
			const FRegistry::FTicket Outer = Registry.Request(NestedRequestKey);
			const FRegistry::FTicket Nested = Registry.Request(NestedRequestKey);
			TestTrue(TEXT("The nested request waits for the last launched work, not for the open request"), Nested.Previous == Works[0]);

			Works.Add(LaunchWork(2, Nested.Previous, UE::Tasks::FTask()));
			Registry.SetWork(Nested, Works.Last());

			Works.Add(LaunchWork(1, Outer.Previous, Works.Last()));
			Registry.SetWork(Outer, Works.Last());

			const FRegistry::FTicket Following = Registry.Request(NestedRequestKey);
			Works.Add(LaunchWork(3, Following.Previous, UE::Tasks::FTask()));
			Registry.SetWork(Following, Works.Last());

			// A request whose work is never set does not block the requests after it.
			Registry.Request(NestedRequestKey);
			const FRegistry::FTicket AfterAbandoned = Registry.Request(NestedRequestKey);
			TestTrue(TEXT("A request without work is skipped by later requests"), AfterAbandoned.Previous == Works.Last());

			Gates.Open();
		}

		TestTrue(TEXT("No work is left waiting"), AreAllCompleted(Works));
		TestTrue(TEXT("Requests after a nested request wait for both the nested and the outer request"), ExecutionOrder == TArray<int32>({ 0, 2, 1, 3 }));

		const TOptional<int32> FirstPublished = Registry.FindPublishedBefore(NestedRequestKey, MAX_uint32);
		TestTrue(TEXT("PublishIfUnset keeps the value of the first work to run"), FirstPublished.IsSet() && *FirstPublished == 0);
	}

	// An open outer request (index 0) whose nested request (index 1) publishes first: the outer never sees the nested
	// value, whether it reads before or after the nested work ran, and every later request does.
	FRegistry Registry;
	const FRegistry::FTicket Outer = Registry.Request(NestedRequestKey);
	const FRegistry::FTicket Nested = Registry.Request(NestedRequestKey);
	TestFalse(TEXT("Nothing is visible before anything is published"), Registry.FindPublishedBefore(NestedRequestKey, Outer.RequestIndex).IsSet());
	TestTrue(TEXT("The nested request publishes first"), Registry.PublishIfUnset(NestedRequestKey, Nested.RequestIndex, 7));
	TestFalse(TEXT("The outer request does not see a value published by a later request"), Registry.FindPublishedBefore(NestedRequestKey, Outer.RequestIndex).IsSet());
	TestFalse(TEXT("Later publishers do not replace the value"), Registry.PublishIfUnset(NestedRequestKey, Outer.RequestIndex, 8));
	const FRegistry::FTicket Later = Registry.Request(NestedRequestKey);
	const TOptional<int32> SeenByLater = Registry.FindPublishedBefore(NestedRequestKey, Later.RequestIndex);
	TestTrue(TEXT("A later request sees the published value"), SeenByLater.IsSet() && *SeenByLater == 7);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutableDeterminismCacheTest,
	"System.Plugins.Mutable.Determinism.CacheSharesFirstValue", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMutableDeterminismCacheTest::RunTest(const FString& Parameters)
{
	constexpr int32 NumGenerators = 4;

	for (const EGateOrder Order : AllGateOrders)
	{
		TDeterministicCache<int32, TSharedPtr<int32>> Cache;
		TArray<TSharedPtr<int32>> Results;
		Results.SetNum(NumGenerators);

		// Every generator misses before any of them stores its result: the double miss the cache has to resolve.
		for (int32 Generator = 0; Generator < NumGenerators; ++Generator)
		{
			TestFalse(TEXT("A key that was never stored is not found"), Cache.Find(CacheKey).IsSet());
		}

		TArray<UE::Tasks::FTask> Works;
		{
			FGates Gates(NumGenerators, Order);
			for (int32 Generator = 0; Generator < NumGenerators; ++Generator)
			{
				// Each generator makes its own instance with the same content, as a pure generation would.
				Works.Add(LaunchInline([&Cache, &Results, Generator]()
					{
						Results[Generator] = Cache.FindOrAdd(CacheKey, MakeShared<int32>(42));
					},
					UE::Tasks::Prerequisites(Gates.Events[Generator])));
			}

			Gates.Open();
		}

		TestTrue(TEXT("Every generator completes"), AreAllCompleted(Works));

		const TSharedPtr<int32> Cached = Cache.Find(CacheKey).Get(nullptr);
		TestTrue(TEXT("The key is cached"), Cached.IsValid());
		for (const TSharedPtr<int32>& Result : Results)
		{
			TestTrue(TEXT("Every generator ends up with the cached instance"), Result == Cached);
		}
		TestEqual(TEXT("The cached value has the generated content"), Cached.IsValid() ? *Cached : 0, 42);
	}
	return true;
}
	

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutableDeterminismLinkedArgsPaddingTest,
	"System.Plugins.Mutable.Determinism.LinkedArgsIgnorePadding", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMutableDeterminismLinkedArgsPaddingTest::RunTest(const FString& Parameters)
{
	// The bytecode must only depend on the members of an op, not on the padding bytes of the structs they came from,
	// which hold whatever the process that built them left in memory.
	TArray<uint8> ByteCodes[2];
	for (int32 Variant = 0; Variant < 2; ++Variant)
	{
		FImageDesc Desc;
		Desc.m_size = FImageSize(2048, 2048);
		Desc.m_format = EImageFormat::None;
		Desc.FormatIfAlpha = EImageFormat::None;
		Desc.m_lods = 1;

		Ptr<ASTOpReferenceResource> Op = new ASTOpReferenceResource();
		Op->Type = EOpType::IM_REFERENCE;
		Op->ID = 42;
		Op->bForceLoad = false;
		FMemory::Memset(&Op->ImageDesc, uint8(Variant == 0 ? 0x00 : 0xFF), sizeof(Op->ImageDesc));
		Op->ImageDesc.m_size = Desc.m_size;
		Op->ImageDesc.m_format = Desc.m_format;
		Op->ImageDesc.FormatIfAlpha = Desc.FormatIfAlpha;
		Op->ImageDesc.m_lods = Desc.m_lods;

		FProgram Program;
		Op->Link(Program, nullptr);
		ByteCodes[Variant] = Program.ByteCode;
	}

	TestTrue(TEXT("The op was linked"), !ByteCodes[0].IsEmpty());
	TestTrue(TEXT("Linked image reference args do not depend on descriptor padding"), ByteCodes[0] == ByteCodes[1]);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutableDeterminismCurveKeysPaddingTest,
	"System.Plugins.Mutable.Determinism.SerialisedCurveKeysIgnorePadding", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMutableDeterminismCurveKeysPaddingTest::RunTest(const FString& Parameters)
{
	// Curve keys are written as raw memory, so their padding byte must not carry what the key's allocation held.
	TArray<uint8> Written[2];
	for (int32 Variant = 0; Variant < 2; ++Variant)
	{
		TArray<FRichCurveKey> Keys;
		Keys.SetNumUninitialized(2);
		FMemory::Memset(Keys.GetData(), uint8(Variant == 0 ? 0x00 : 0xFF), Keys.Num() * sizeof(FRichCurveKey));
		for (int32 KeyIndex = 0; KeyIndex < Keys.Num(); ++KeyIndex)
		{
			FRichCurveKey& Key = Keys[KeyIndex];
			Key.InterpMode = RCIM_Cubic;
			Key.TangentMode = RCTM_Auto;
			Key.TangentWeightMode = RCTWM_WeightedNone;
			Key.Time = float(KeyIndex);
			Key.Value = 0.5f;
			Key.ArriveTangent = 0.0f;
			Key.ArriveTangentWeight = 0.0f;
			Key.LeaveTangent = 0.0f;
			Key.LeaveTangentWeight = 0.0f;
		}

		FOutputMemoryStream Stream;
		FOutputArchive Archive(&Stream);
		Archive << Keys;
		Archive << Keys[0];
		Written[Variant] = TArray<uint8>(Stream.GetBuffer(), Stream.GetBufferSize());
	}

	TestTrue(TEXT("Keys were written"), !Written[0].IsEmpty());
	TestTrue(TEXT("Serialised curve keys do not depend on padding"), Written[0] == Written[1]);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMutableDeterminismUniqueMeshIdsTest,
	"System.Plugins.Mutable.Determinism.UniqueMeshIdsVerifyContent", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMutableDeterminismUniqueMeshIdsTest::RunTest(const FString& Parameters)
{
	// Every request uses the same key, as if the content hashes collided. Equal content must share an id, different content
	// must get different ids, and the ids must not depend on the order of the requests.
	constexpr uint64 CollidingKey = 0x5EED;
	constexpr uint32 PreferredIdA = 100;
	constexpr uint32 PreferredIdB = 200;
	const uint8 ContentA[] = { 1, 2, 3 };
	const uint8 ContentB[] = { 4, 5, 6 };

	uint32 ContentIds[2][2] = {};
	for (int32 Order = 0; Order < 2; ++Order)
	{
		FUniqueMeshIds Ids;
		uint32& IdA = ContentIds[Order][0];
		uint32& IdB = ContentIds[Order][1];
		if (Order == 0)
		{
			IdA = Ids.FindOrReserve(CollidingKey, PreferredIdA, ContentA);
			IdB = Ids.FindOrReserve(CollidingKey, PreferredIdB, ContentB);
		}
		else
		{
			IdB = Ids.FindOrReserve(CollidingKey, PreferredIdB, ContentB);
			IdA = Ids.FindOrReserve(CollidingKey, PreferredIdA, ContentA);
		}

		TestNotEqual(TEXT("Contents with colliding keys get different ids"), IdA, IdB);
		TestEqual(TEXT("Equal content shares the id"), Ids.FindOrReserve(CollidingKey, PreferredIdA, ContentA), IdA);
	}
	TestTrue(TEXT("Content ids do not depend on request order"), ContentIds[0][0] == ContentIds[1][0] && ContentIds[0][1] == ContentIds[1][1]);

	{
		FUniqueMeshIds Ids;
		const uint32 IdA = Ids.FindOrReserve(CollidingKey, PreferredIdA, ContentA);
		const uint32 IdB = Ids.FindOrReserve(CollidingKey, PreferredIdA, ContentB);
		TestNotEqual(TEXT("Contents with colliding keys and preferred ids get different ids"), IdA, IdB);
	}

	// Mesh entries are compared on their data. The stored meshes have their prefix set, the new ones do not.
	const auto MakeMesh = [](uint32 Data)
	{
		TManagedPtr<FMesh> Mesh = MakeManaged<FMesh>();
		Mesh->MorphDataBuffer.Add(Data);
		return Mesh;
	};

	uint32 MeshIds[2][2] = {};
	for (int32 Order = 0; Order < 2; ++Order)
	{
		FUniqueMeshIds Ids;
		const TManagedPtr<FMesh> MeshA = MakeMesh(1);
		const TManagedPtr<FMesh> MeshB = MakeMesh(2);
		uint32& IdA = MeshIds[Order][0];
		uint32& IdB = MeshIds[Order][1];
		if (Order == 0)
		{
			IdA = Ids.FindOrReserve(CollidingKey, PreferredIdA, MeshA);
			IdB = Ids.FindOrReserve(CollidingKey, PreferredIdB, MeshB);
		}
		else
		{
			IdB = Ids.FindOrReserve(CollidingKey, PreferredIdB, MeshB);
			IdA = Ids.FindOrReserve(CollidingKey, PreferredIdA, MeshA);
		}

		TestNotEqual(TEXT("Meshes with colliding keys get different prefixes"), IdA, IdB);
		TestTrue(TEXT("The mesh takes its prefix"), MeshA->MeshIDPrefix == IdA && MeshB->MeshIDPrefix == IdB);

		const TManagedPtr<FMesh> CopyOfA = MakeMesh(1);
		TestEqual(TEXT("Equal mesh data shares the prefix"), Ids.FindOrReserve(CollidingKey, PreferredIdA, CopyOfA), IdA);
		TestEqual(TEXT("The shared prefix is set on the mesh"), CopyOfA->MeshIDPrefix, IdA);
	}
	TestTrue(TEXT("Mesh prefixes do not depend on request order"), MeshIds[0][0] == MeshIds[1][0] && MeshIds[0][1] == MeshIds[1][1]);
	return true;
}
}

#endif // WITH_DEV_AUTOMATION_TESTS
