// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Editor.h"
#include "EngineUtils.h"
#include "PCGComponent.h"
#include "PCGEditorSubsystem.h"
#include "PCGGraph.h"
#include "PCGModule.h"
#include "PCGVolume.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "StructUtils/PropertyBag.h"
#include "Templates/ValueOrError.h"
#include "Tests/PCGEditorScriptingTestFixture.h"
#include "UObject/StrongObjectPtr.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace PCGEditorScriptingTest
{
	FScopedTestWorld::FScopedTestWorld()
	{
		check(IsInGameThread() && GEditor);
		PreviousEditorWorld.Reset(GEditor->GetEditorWorldContext().World());
		PreviousGWorld.Reset(GWorld);

		UWorld::InitializationValues Initialization;
		Initialization.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
		const FName WorldName = MakeUniqueObjectName(GetTransientPackage(), UWorld::StaticClass(), TEXT("PCGEditorScriptingTestWorld"));
		World.Reset(UWorld::CreateWorld(EWorldType::Editor, false, WorldName, GetTransientPackage(), false, ERHIFeatureLevel::Num, &Initialization));
		check(World);
		World->SetFlags(RF_Transient);

		GEditor->GetEditorWorldContext().SetCurrentWorld(World.Get());
		GWorld = World.Get();
	}

	FScopedTestWorld::~FScopedTestWorld()
	{
		check(IsInGameThread() && GEditor);
		World->DestroyWorld(false);
		GEditor->GetEditorWorldContext().SetCurrentWorld(PreviousEditorWorld.Get());
		GWorld = PreviousGWorld.Get();
	}
}

namespace GraphInstanceTestHelpers
{
	void AddFloatUserParam(UPCGGraph* Graph, FName Name)
	{
		FPropertyBagPropertyDesc Desc(Name, EPropertyBagPropertyType::Float);
		Graph->AddUserParameters({Desc});
	}

	const FProperty* FindParamProperty(UPCGGraphInstance* Instance, FName Name)
	{
		const FInstancedPropertyBag& Bag = Instance->ParametersOverrides.Parameters;
		const FPropertyBagPropertyDesc* Desc = Bag.FindPropertyDescByName(Name);
		return Desc ? Desc->CachedProperty : nullptr;
	}
}

BEGIN_DEFINE_SPEC(FPCGEditorScriptingGraphInstanceSpec, "Plugins.PCG.Editor.Scripting.GraphInstance",
	PCGEditorScriptingTest::Flags)
	PCG_TEST_EXCEPTION_HELPERS()

	TUniquePtr<PCGEditorScriptingTest::FScopedTestWorld> TestWorld;
	TStrongObjectPtr<UWorld> World;
	TStrongObjectPtr<UPCGGraph> Graph;
	TStrongObjectPtr<APCGVolume> Volume;
	TStrongObjectPtr<APCGVolume> SpawnedVolume;  // tracked by SpawnGraphInstance test for cleanup
END_DEFINE_SPEC(FPCGEditorScriptingGraphInstanceSpec)

void FPCGEditorScriptingGraphInstanceSpec::Define()
{
	BeforeEach([this]()
	{
		ExceptionHandler = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
		TestWorld = MakeUnique<PCGEditorScriptingTest::FScopedTestWorld>();
		World.Reset(TestWorld->GetWorld());
		if (!World)
		{
			return;
		}
		Graph.Reset(NewObject<UPCGGraph>(GetTransientPackage()));
		Volume.Reset(World->SpawnActor<APCGVolume>());
		if (Volume && Volume->PCGComponent)
		{
			Volume->PCGComponent->SetGraphLocal(Graph.Get());
		}
	});

	AfterEach([this]()
	{
		if (SpawnedVolume)
		{
			SpawnedVolume->Destroy();
			SpawnedVolume.Reset();
		}
		if (Volume)
		{
			Volume->Destroy();
			Volume.Reset();
		}
		Graph.Reset();
		World.Reset();
		TestWorld.Reset();
		if (ExceptionHandler.IsValid())
		{
			ExpectNoException();
		}
	});

	Describe(TEXT("TestWorldIsolation"), [this]()
	{
		It(TEXT("routes spawning to the test world and restores the previous world"), [this]()
		{
			TestNotNull(TEXT("Outer test world"), World.Get());
			TestNotNull(TEXT("Outer test volume"), Volume.Get());
			if (World.Get() == nullptr || Volume.Get() == nullptr)
			{
				return;
			}

			{
				PCGEditorScriptingTest::FScopedTestWorld NestedWorld;
				TestNotNull(TEXT("Nested test world"), NestedWorld.GetWorld());
				if (NestedWorld.GetWorld() == nullptr)
				{
					return;
				}

				TestTrue(TEXT("Worlds are distinct"), NestedWorld.GetWorld() != World.Get());
				TestTrue(TEXT("New test world contains no PCG instances"), PCGEditorScriptingTest::GetSubsystem().ListGraphInstances().IsEmpty());
				const FPCGGraphInstanceInfo Instance = PCGEditorScriptingTest::GetSubsystem().SpawnGraphInstance(
					Graph.Get(), TEXT("IsolatedTestVolume"), FTransform::Identity, FString());
				TestNotNull(TEXT("Spawned test volume"), Instance.Actor.Get());
				if (Instance.Actor.Get() == nullptr)
				{
					return;
				}

				TestEqual(TEXT("Spawn belongs to nested test world"), Instance.Actor->GetWorld(), NestedWorld.GetWorld());
			}

			TestEqual(TEXT("Editor context restored"), GEditor->GetEditorWorldContext().World(), World.Get());
			TestEqual(TEXT("GWorld restored"), static_cast<UWorld*>(GWorld), World.Get());
			TestTrue(TEXT("Existing volume survives"), IsValid(Volume.Get()) && !Volume->IsActorBeingDestroyed());
		});
	});

	Describe(TEXT("ListGraphInstances"), [this]()
	{
		It(TEXT("discovers the spawned APCGVolume"), [this]()
		{
			TestNotNull(TEXT("World"), World.Get());
			if (World.Get() == nullptr)
			{
				return;
			}

			TestNotNull(TEXT("Volume"), Volume.Get());
			if (World.Get() == nullptr || Volume.Get() == nullptr)
			{
				return;
			}

			TArray<FPCGGraphInstanceInfo> Instances;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				Instances = PCGEditorScriptingTest::GetSubsystem().ListGraphInstances();
			});

			const FPCGGraphInstanceInfo* Found = Instances.FindByPredicate(
				[this](const FPCGGraphInstanceInfo& Info) { return Info.Actor == Volume.Get(); });
			TestNotNull(TEXT("Volume listed"), Found);
			if (Found == nullptr)
			{
				return;
			}

			{
				TestEqual(TEXT("Reported graph"), Found->Graph.Get(), Graph.Get());
			}
		});
	});

	Describe(TEXT("SpawnGraphInstance"), [this]()
	{
		It(TEXT("spawns a PCGVolume backed by the requested graph"), [this]()
		{
			TestNotNull(TEXT("World"), World.Get());
			if (World.Get() == nullptr)
			{
				return;
			}

			FPCGGraphInstanceInfo Info;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				Info = PCGEditorScriptingTest::GetSubsystem().SpawnGraphInstance(
					Graph.Get(), TEXT("AutoSpawnVol"), FTransform::Identity, FString());
			});
			SpawnedVolume.Reset(Info.Actor);  // claim for cleanup in AfterEach

			TestNotNull(TEXT("Spawned actor"), SpawnedVolume.Get());
			if (SpawnedVolume.Get() == nullptr)
			{
				return;
			}
			TestEqual(TEXT("Reported graph"), Info.Graph.Get(), Graph.Get());

			// Discoverable via the world iterator that ListGraphInstances itself uses.
			bool bFoundInWorld = false;
			for (TActorIterator<APCGVolume> It(World.Get()); It; ++It)
			{
				if (*It == SpawnedVolume.Get())
				{
					bFoundInWorld = true;
					break;
				}
			}
			TestTrue(TEXT("Spawned actor in editor world"), bFoundInWorld);
		});

		It(TEXT("spawns a PCG Volume with a standard PCG component"), [this]()
		{
			TestNotNull(TEXT("World"), World.Get());
			if (World.Get() == nullptr)
			{
				return;
			}

			FPCGGraphInstanceInfo Info;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				Info = PCGEditorScriptingTest::GetSubsystem().SpawnGraphInstance(
					Graph.Get(), TEXT("AutoSpawnPolicyVol"), FTransform::Identity, FString());
			});
			SpawnedVolume.Reset(Info.Actor);

			TestNotNull(TEXT("Spawned actor"), SpawnedVolume.Get());
			if (SpawnedVolume.Get() == nullptr)
			{
				return;
			}

			UClass* ExpectedVolumeClass = APCGVolume::StaticClass();
			UClass* ExpectedComponentClass = UPCGComponent::StaticClass();
			TestTrue(TEXT("Volume class"), SpawnedVolume->GetClass() == ExpectedVolumeClass);

			UPCGComponent* Component = SpawnedVolume->PCGComponent;
			TestNotNull(TEXT("PCG component"), Component);
			if (Component == nullptr)
			{
				return;
			}

			{
				TestTrue(TEXT("Component class"), Component->GetClass() == ExpectedComponentClass);
				TestEqual(TEXT("Component graph"), Component->GetGraph(), Graph.Get());
			}
		});
	});

	Describe(TEXT("GetGraphInstanceParams"), [this]()
	{
		It(TEXT("returns the override bag with the graph's user parameters"), [this]()
		{
			TestNotNull(TEXT("Volume"), Volume.Get());
			if (Volume.Get() == nullptr)
			{
				return;
			}
			GraphInstanceTestHelpers::AddFloatUserParam(Graph.Get(), FName(TEXT("Density")));
			Volume->PCGComponent->SetGraphLocal(Graph.Get());  // refresh instance bag

			FInstancedPropertyBag Result;
			ExceptionHandler->CaptureErrorsIn([&]()
			{
				Result = PCGEditorScriptingTest::GetSubsystem().GetGraphInstanceParams(Volume.Get());
			});
			TestNotNull(TEXT("Density present"),
				Result.FindPropertyDescByName(FName(TEXT("Density"))));
		});
	});

	Describe(TEXT("SetGraphInstanceParams"), [this]()
	{
		It(TEXT("writes JSON overrides into the graph instance bag"), [this]()
		{
			TestNotNull(TEXT("Volume"), Volume.Get());
			if (Volume.Get() == nullptr)
			{
				return;
			}
			GraphInstanceTestHelpers::AddFloatUserParam(Graph.Get(), FName(TEXT("Density")));
			Volume->PCGComponent->SetGraphLocal(Graph.Get());

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().SetGraphInstanceParams(Volume.Get(), TEXT("{\"Density\": 0.42}"));
			});

			UPCGGraphInstance* Instance = Volume->PCGComponent->GetGraphInstance();
			TestNotNull(TEXT("Graph instance"), Instance);
			if (Instance == nullptr)
			{
				return;
			}
			const FProperty* DensityProp = GraphInstanceTestHelpers::FindParamProperty(Instance, FName(TEXT("Density")));
			TestNotNull(TEXT("Density property reflected"), DensityProp);
			if (DensityProp == nullptr)
			{
				return;
			}

			{
				TestTrue(TEXT("Density marked overridden"),
					Instance->IsPropertyOverridden(DensityProp));
			}

			const TValueOrError<float, EPropertyBagResult> Value =
				Instance->ParametersOverrides.Parameters.GetValueFloat(FName(TEXT("Density")));
			if (TestTrue(TEXT("Density read back ok"), Value.IsValid()))
			{
				TestEqual(TEXT("Density value"), Value.GetValue(), 0.42f);
			}
		});

		It(TEXT("restores values and override flags when property conversion fails"), [this]()
		{
			if (Graph.Get() == nullptr || Volume.Get() == nullptr || Volume->PCGComponent == nullptr)
			{
				AddError(TEXT("Missing graph or test volume component"));
				return;
			}

			GraphInstanceTestHelpers::AddFloatUserParam(Graph.Get(), FName("Density"));
			GraphInstanceTestHelpers::AddFloatUserParam(Graph.Get(), FName("Radius"));
			Volume->PCGComponent->SetGraphLocal(Graph.Get());
			UPCGGraphInstance* Instance = Volume->PCGComponent->GetGraphInstance();
			TestNotNull(TEXT("Graph instance"), Instance);
			if (Instance == nullptr)
			{
				return;
			}

			ExceptionHandler->CaptureErrorsIn([this]()
			{
				PCGEditorScriptingTest::GetSubsystem().SetGraphInstanceParams(Volume.Get(), TEXT("{\"Density\": 0.42}"));
			});
			ExpectNoException();

			ExceptionHandler = MakeUnique<UE::ToolsetRegistry::FToolCallExceptionHandler>();
			ExceptionHandler->CaptureErrorsIn([this]()
			{
				PCGEditorScriptingTest::GetSubsystem().SetGraphInstanceParams(Volume.Get(), TEXT("{\"Density\": 0.9, \"Radius\": {}}"));
			});
			ExpectException();

			const FProperty* DensityProperty = GraphInstanceTestHelpers::FindParamProperty(Instance, FName("Density"));
			const FProperty* RadiusProperty = GraphInstanceTestHelpers::FindParamProperty(Instance, FName("Radius"));
			TestNotNull(TEXT("Density property"), DensityProperty);
			TestNotNull(TEXT("Radius property"), RadiusProperty);
			if (DensityProperty == nullptr || RadiusProperty == nullptr)
			{
				return;
			}

			TestTrue(TEXT("Existing override preserved"), Instance->IsPropertyOverridden(DensityProperty));
			TestFalse(TEXT("Failed write does not enable a new override"), Instance->IsPropertyOverridden(RadiusProperty));
			const TValueOrError<float, EPropertyBagResult> Density = Instance->ParametersOverrides.Parameters.GetValueFloat(FName("Density"));
			const TValueOrError<float, EPropertyBagResult> Radius = Instance->ParametersOverrides.Parameters.GetValueFloat(FName("Radius"));
			TestTrue(TEXT("Density remains readable"), Density.IsValid());
			TestTrue(TEXT("Radius remains readable"), Radius.IsValid());
			if (Density.HasError() || Radius.HasError())
			{
				return;
			}

			TestEqual(TEXT("Existing value restored"), Density.GetValue(), 0.42f);
			TestEqual(TEXT("Default value preserved"), Radius.GetValue(), 0.0f);
		});

		It(TEXT("raises on malformed JSON"), [this]()
		{
			TestNotNull(TEXT("Volume"), Volume.Get());
			if (Volume.Get() == nullptr)
			{
				return;
			}
			GraphInstanceTestHelpers::AddFloatUserParam(Graph.Get(), FName(TEXT("Density")));
			Volume->PCGComponent->SetGraphLocal(Graph.Get());

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().SetGraphInstanceParams(Volume.Get(), TEXT("{broken: json"));
			});

			ExpectException();

			UPCGGraphInstance* Instance = Volume->PCGComponent->GetGraphInstance();
			TestNotNull(TEXT("Graph instance"), Instance);
			if (Instance == nullptr)
			{
				return;
			}

			{
				const FProperty* DensityProp = GraphInstanceTestHelpers::FindParamProperty(Instance, FName(TEXT("Density")));
				TestNotNull(TEXT("Density property reflected"), DensityProp);
				if (DensityProp == nullptr)
				{
					return;
				}

				{
					TestFalse(TEXT("Density not marked overridden after failed parse"),
						Instance->IsPropertyOverridden(DensityProp));
				}
			}
		});

		It(TEXT("ignores valid JSON that names a non-existent param"), [this]()
		{
			TestNotNull(TEXT("Volume"), Volume.Get());
			if (Volume.Get() == nullptr)
			{
				return;
			}
			GraphInstanceTestHelpers::AddFloatUserParam(Graph.Get(), FName(TEXT("Density")));
			Volume->PCGComponent->SetGraphLocal(Graph.Get());

			/* Unknown keys are silently skipped, and the property bag's deserializer tolerates
			 * unknown fields. Pin the invariant the AI agent relies on: an unknown param name
			 * does NOT spuriously mark a real param as overridden, and the call still returns true.
			 */

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().SetGraphInstanceParams(Volume.Get(), TEXT("{\"Ghost\": 99}"));
			});

			UPCGGraphInstance* Instance = Volume->PCGComponent->GetGraphInstance();
			TestNotNull(TEXT("Graph instance"), Instance);
			if (Instance == nullptr)
			{
				return;
			}
			const FProperty* DensityProp = GraphInstanceTestHelpers::FindParamProperty(Instance, FName(TEXT("Density")));
			TestNotNull(TEXT("Density property reflected"), DensityProp);
			if (DensityProp == nullptr)
			{
				return;
			}

			{
				TestFalse(TEXT("Density not marked overridden by unknown-key write"),
					Instance->IsPropertyOverridden(DensityProp));
			}
			TestNull(TEXT("Ghost did not get added to the bag"),
				Instance->ParametersOverrides.Parameters.FindPropertyDescByName(FName(TEXT("Ghost"))));
		});
	});

	Describe(TEXT("ResetGraphInstanceParams"), [this]()
	{
		It(TEXT("clears a previously-set override"), [this]()
		{
			TestNotNull(TEXT("Volume"), Volume.Get());
			if (Volume.Get() == nullptr)
			{
				return;
			}
			GraphInstanceTestHelpers::AddFloatUserParam(Graph.Get(), FName(TEXT("Density")));
			Volume->PCGComponent->SetGraphLocal(Graph.Get());

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().SetGraphInstanceParams(Volume.Get(), TEXT("{\"Density\": 0.42}"));
			});

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().ResetGraphInstanceParams(Volume.Get(), {FName(TEXT("Density"))});
			});

			UPCGGraphInstance* Instance = Volume->PCGComponent->GetGraphInstance();
			TestNotNull(TEXT("Graph instance"), Instance);
			if (Instance == nullptr)
			{
				return;
			}
			const FProperty* DensityProp = GraphInstanceTestHelpers::FindParamProperty(Instance, FName(TEXT("Density")));
			TestNotNull(TEXT("Density property reflected"), DensityProp);
			if (DensityProp == nullptr)
			{
				return;
			}

			{
				TestFalse(TEXT("Density no longer overridden"),
					Instance->IsPropertyOverridden(DensityProp));
			}
		});

		It(TEXT("reports param names that don't exist on the instance"), [this]()
		{
			TestNotNull(TEXT("Volume"), Volume.Get());
			if (Volume.Get() == nullptr)
			{
				return;
			}
			GraphInstanceTestHelpers::AddFloatUserParam(Graph.Get(), FName(TEXT("Density")));
			Volume->PCGComponent->SetGraphLocal(Graph.Get());

			ExceptionHandler->CaptureErrorsIn([&]()
			{
				PCGEditorScriptingTest::GetSubsystem().ResetGraphInstanceParams(Volume.Get(),
					{FName(TEXT("Density")), FName(TEXT("Ghost"))});
			});

			ExpectExceptionContains(TEXT("the following parameters were not found: Ghost"));
		});
	});
}

#endif  // WITH_DEV_AUTOMATION_TESTS
