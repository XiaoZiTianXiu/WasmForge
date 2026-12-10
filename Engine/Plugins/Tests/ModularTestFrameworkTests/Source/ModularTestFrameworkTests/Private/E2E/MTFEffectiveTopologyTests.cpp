// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFEffectiveTopologyTests.h"

#include "E2E/MTFBackendRequirement.h"
#include "E2E/MTFEnv.h"
#include "E2E/MTFOpMacros.h"
#include "E2E/MTFRoles.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/GameModeBase.h"
#include "Engine/World.h"
#include "Misc/App.h"
#include "Slate/SceneViewport.h"
#include "UnrealClient.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MTFEffectiveTopologyTests)

namespace
{
	int32 CountClients(const FMTFEnvBuilder& Builder)
	{
		int32 ClientCount = 0;

		for (const FMTFRoleSpec& Role : Builder.GetRoles())
		{
			if (!Role.IsServer())
			{
				++ClientCount;
			}
		}

		return ClientCount;
	}

	const FMTFRoleSpec* FindServer(const FMTFEnvBuilder& Builder)
	{
		for (const FMTFRoleSpec& Role : Builder.GetRoles())
		{
			if (Role.IsServer())
			{
				return &Role;
			}
		}

		return nullptr;
	}

	const FMTFRoleSpec* FindClient(const FMTFEnvBuilder& Builder, int32 ClientIndex)
	{
		int32 SeenClients = 0;

		for (const FMTFRoleSpec& Role : Builder.GetRoles())
		{
			if (Role.IsServer())
			{
				continue;
			}

			if (SeenClients == ClientIndex)
			{
				return &Role;
			}

			++SeenClients;
		}

		return nullptr;
	}
}

void UMTFTopo_CppRenderingSuite::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer();
	Builder.RequireClient().WithRendering();
}

int32 UMTFTopo_DeclaredSuite::GetDeclaredClientCount_Implementation() const
{
	return 4;
}

bool UMTFTopo_DeclaredSuite::RequiresClientRendering_Implementation(int32 ClientIndex) const
{
	return ClientIndex % 2 == 0;
}

EMTFBackend UMTFTopo_DeclaredSuite::GetDeclaredBackend_Implementation() const
{
	return EMTFBackend::MultiProcess;
}

void UMTFTopo_CppBackendSuite::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer();
	Builder.RequireClient();
	Builder.RequireBackend(EMTFBackend::InProcess);
}

EMTFBackend UMTFTopo_CppBackendSuite::GetDeclaredBackend_Implementation() const
{
	return EMTFBackend::MultiProcess;
}

FString UMTFTopo_DeclaredEnvSuite::GetDeclaredMap_Implementation() const
{
	return TEXT("/Game/Test/HookMap");
}

TSubclassOf<AGameModeBase> UMTFTopo_DeclaredEnvSuite::GetDeclaredGameMode_Implementation() const
{
	return AGameModeBase::StaticClass();
}

void UMTFTopo_CppMapSuite::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer().WithMap(TEXT("/Game/Test/CppMap"));
	Builder.RequireClient();
}

FString UMTFTopo_CppMapSuite::GetDeclaredMap_Implementation() const
{
	return TEXT("/Game/Test/HookMap");
}

void UMTFTopo_CppBackendOnlySuite::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer();
	Builder.RequireClient();
	Builder.RequireBackend(EMTFBackend::InProcess);
}

void UMTFTopo_CppMultiRenderSuite::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer();
	Builder.RequireClient();
	Builder.RequireClient().WithRendering();
	Builder.RequireClient();
}

void UMTFTopo_ShrinkGuardSuite::DeclareTopology(FMTFEnvBuilder& Builder)
{
	Builder.RequireServer();
	Builder.RequireClients(3);
}

int32 UMTFTopo_ShrinkGuardSuite::GetDeclaredClientCount_Implementation() const
{
	return 1;
}

bool UMTFTopo_ScriptRenderingSuite::RequiresClientRendering_Implementation(int32 ClientIndex) const
{
	return true;
}

EMTFBackend UMTFTopo_ScriptRenderingSuite::GetDeclaredBackend_Implementation() const
{
	return EMTFBackend::MultiProcess;
}

TSubclassOf<UModularTestSuite> UMTFTopo_ScriptRenderingWorkerHasRHI::GetTestSuite_Implementation() const
{
	return UMTFTopo_ScriptRenderingSuite::StaticClass();
}

void UMTFTopo_ScriptRenderingWorkerHasRHI::RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client)
{
	TEST_REQUIRE_TRUE(TEXT("Server ready and client connected"), Env->TickUntilRolesReady());

	// A -NullRHI worker never builds a game viewport, so a sized one proves the hook reached the spawn arg.
	const bool bViewportSized = Env->TickUntilInline(Client, MTF_OP(TEXT("ScriptRenderingViewportSized")), [](UWorld* World) -> bool
	{
		const UGameViewportClient* ViewportClient = World != nullptr ? World->GetGameViewport() : nullptr;
		const FViewport* Viewport = ViewportClient != nullptr ? ViewportClient->Viewport : nullptr;

		return Viewport != nullptr && Viewport->GetSizeXY().GetMin() > 0;
	});

	TEST_REQUIRE_TRUE(TEXT("Hook-declared rendering client reports a sized game viewport"), bViewportSized);

	const bool bWorkerRenders = Client->RunInline(MTF_OP(TEXT("ScriptRenderingWorkerHasRHI")), [](UWorld* World) -> bool
	{
		return FApp::CanEverRender();
	});

	TEST_ASSERT_TRUE(TEXT("Worker spawned with a real RHI from a hook-declared topology"), bWorkerRenders);
}

void UMTFEffectiveTopologySpec::Define()
{
	Describe(TEXT("MTF effective topology"), [this]()
	{
		It(TEXT("keeps a C++ rendering role when every hook is at its default"), [this]()
		{
			FMTFEnvBuilder Builder;
			GetDefault<UMTFTopo_CppRenderingSuite>()->BuildEffectiveTopology(Builder);

			TEST_ASSERT_EQUAL_INT(TEXT("Client count"), CountClients(Builder), 1);

			const FMTFRoleSpec* Client = FindClient(Builder, 0);
			TEST_REQUIRE_TRUE(TEXT("Client 0 resolved"), Client != nullptr);
			TEST_ASSERT_TRUE(TEXT("C++ rendering survives a default hook"), Client->UsesRendering());
		});

		It(TEXT("builds the client count a script suite declares"), [this]()
		{
			FMTFEnvBuilder Builder;
			GetDefault<UMTFTopo_DeclaredSuite>()->BuildEffectiveTopology(Builder);

			TEST_ASSERT_EQUAL_INT(TEXT("Client count"), CountClients(Builder), 4);
		});

		It(TEXT("renders only the client indices the hook names"), [this]()
		{
			FMTFEnvBuilder Builder;
			GetDefault<UMTFTopo_DeclaredSuite>()->BuildEffectiveTopology(Builder);

			for (int32 ClientIndex = 0; ClientIndex < 4; ++ClientIndex)
			{
				const FMTFRoleSpec* Client = FindClient(Builder, ClientIndex);
				TEST_REQUIRE_TRUE(*FString::Printf(TEXT("Client %d resolved"), ClientIndex), Client != nullptr);
				TEST_ASSERT_TRUE(*FString::Printf(TEXT("Client %d rendering matches the hook"), ClientIndex), Client->UsesRendering() == (ClientIndex % 2 == 0));
			}
		});

		It(TEXT("never marks the server rendering"), [this]()
		{
			FMTFEnvBuilder Builder;
			GetDefault<UMTFTopo_DeclaredSuite>()->BuildEffectiveTopology(Builder);

			const FMTFRoleSpec* Server = FindServer(Builder);
			TEST_REQUIRE_TRUE(TEXT("Server resolved"), Server != nullptr);
			TEST_ASSERT_FALSE(TEXT("Server is not rendering"), Server->UsesRendering());
		});

		It(TEXT("pins the backend a script suite declares"), [this]()
		{
			FMTFEnvBuilder Builder;
			GetDefault<UMTFTopo_DeclaredSuite>()->BuildEffectiveTopology(Builder);

			TEST_REQUIRE_TRUE(TEXT("Backend is set"), Builder.GetRequiredBackend().IsSet());
			TEST_ASSERT_TRUE(TEXT("Backend is MultiProcess"), Builder.GetRequiredBackend().GetValue() == EMTFBackend::MultiProcess);
		});

		It(TEXT("lets a C++ backend pin outrank the hook"), [this]()
		{
			FMTFEnvBuilder Builder;
			GetDefault<UMTFTopo_CppBackendSuite>()->BuildEffectiveTopology(Builder);

			TEST_REQUIRE_TRUE(TEXT("Backend is set"), Builder.GetRequiredBackend().IsSet());
			TEST_ASSERT_TRUE(TEXT("C++ InProcess outranks the hook"), Builder.GetRequiredBackend().GetValue() == EMTFBackend::InProcess);
		});

		It(TEXT("never shrinks a client count the C++ topology already declared"), [this]()
		{
			FMTFEnvBuilder Builder;
			GetDefault<UMTFTopo_ShrinkGuardSuite>()->BuildEffectiveTopology(Builder);

			TEST_ASSERT_EQUAL_INT(TEXT("Client count"), CountClients(Builder), 3);
		});

		It(TEXT("reports hook-declared rendering through the suite-pointer form the skip and the UI use"), [this]()
		{
			TEST_ASSERT_TRUE(TEXT("Hook-declared rendering is visible"), UE::MTF::E2E::DoesSuiteRequireRendering(GetDefault<UMTFTopo_DeclaredSuite>()));
			TEST_ASSERT_TRUE(TEXT("C++ rendering is still visible"), UE::MTF::E2E::DoesSuiteRequireRendering(GetDefault<UMTFTopo_CppRenderingSuite>()));
			TEST_ASSERT_FALSE(TEXT("A non-rendering suite is not flagged"), UE::MTF::E2E::DoesSuiteRequireRendering(GetDefault<UMTFTopo_CppBackendSuite>()));
		});

		It(TEXT("surfaces a hook-declared backend through ComputeBackendRequirement"), [this]()
		{
			const UE::MTF::E2E::FMTFBackendRequirement Requirement = UE::MTF::E2E::ComputeBackendRequirement(GetDefault<UMTFTopo_DeclaredSuite>());

			TEST_REQUIRE_TRUE(TEXT("Requirement is set"), Requirement.RequiredBackend.IsSet());
			TEST_ASSERT_TRUE(TEXT("Requirement is MultiProcess"), Requirement.RequiredBackend.GetValue() == EMTFBackend::MultiProcess);
			TEST_ASSERT_TRUE(TEXT("Applicability is Requires"), Requirement.Applicability == UE::MTF::E2E::EMTFBackendApplicability::Requires);
		});

		It(TEXT("applies a hook-declared map and game mode to the server and leaves clients alone"), [this]()
		{
			FMTFEnvBuilder Builder;
			GetDefault<UMTFTopo_DeclaredEnvSuite>()->BuildEffectiveTopology(Builder);

			const FMTFRoleSpec* Server = FindServer(Builder);
			TEST_REQUIRE_TRUE(TEXT("Server resolved"), Server != nullptr);
			TEST_ASSERT_EQUAL_STRING(TEXT("Server map"), Server->GetInitialMap(), FString(TEXT("/Game/Test/HookMap")));
			TEST_ASSERT_TRUE(TEXT("Server has the declared game mode"), Server->GetGameMode() != nullptr);

			const FMTFRoleSpec* Client = FindClient(Builder, 0);
			TEST_REQUIRE_TRUE(TEXT("Client 0 resolved"), Client != nullptr);
			TEST_ASSERT_TRUE(TEXT("Client map stays unset so it does not boot-load a map it will travel off"), Client->GetInitialMap().IsEmpty());
			TEST_ASSERT_TRUE(TEXT("Client has no game mode"), Client->GetGameMode() == nullptr);
		});

		It(TEXT("lets a C++ server map outrank the hook"), [this]()
		{
			FMTFEnvBuilder Builder;
			GetDefault<UMTFTopo_CppMapSuite>()->BuildEffectiveTopology(Builder);

			const FMTFRoleSpec* Server = FindServer(Builder);
			TEST_REQUIRE_TRUE(TEXT("Server resolved"), Server != nullptr);
			TEST_ASSERT_EQUAL_STRING(TEXT("Server keeps its C++ map"), Server->GetInitialMap(), FString(TEXT("/Game/Test/CppMap")));

			const FMTFRoleSpec* Client = FindClient(Builder, 0);
			TEST_REQUIRE_TRUE(TEXT("Client 0 resolved"), Client != nullptr);
			TEST_ASSERT_TRUE(TEXT("Client map stays unset"), Client->GetInitialMap().IsEmpty());
		});

		It(TEXT("clamps a declared client count instead of allocating it during scheduling"), [this]()
		{
			FMTFEnvBuilder Builder;
			Builder.RequireServer();
			Builder.RequireClientsAtLeast(TNumericLimits<int32>::Max());

			TEST_ASSERT_TRUE(TEXT("Client count is clamped"), CountClients(Builder) <= 64);
		});

		It(TEXT("leaves roles mapless when neither C++ nor the hook names one"), [this]()
		{
			FMTFEnvBuilder Builder;
			GetDefault<UMTFTopo_CppRenderingSuite>()->BuildEffectiveTopology(Builder);

			for (const FMTFRoleSpec& Role : Builder.GetRoles())
			{
				TEST_ASSERT_TRUE(TEXT("Role map is empty"), Role.GetInitialMap().IsEmpty());
			}
		});

		It(TEXT("leaves a C++ backend pin alone when every hook is at its default"), [this]()
		{
			FMTFEnvBuilder Builder;
			GetDefault<UMTFTopo_CppBackendOnlySuite>()->BuildEffectiveTopology(Builder);

			TEST_REQUIRE_TRUE(TEXT("Backend is still set"), Builder.GetRequiredBackend().IsSet());
			TEST_ASSERT_TRUE(TEXT("C++ InProcess pin survives the default hook"), Builder.GetRequiredBackend().GetValue() == EMTFBackend::InProcess);
		});

		It(TEXT("pins no backend when neither C++ nor the hook asks for one"), [this]()
		{
			FMTFEnvBuilder Builder;
			GetDefault<UMTFTopo_CppRenderingSuite>()->BuildEffectiveTopology(Builder);

			TEST_ASSERT_FALSE(TEXT("Backend is unset"), Builder.GetRequiredBackend().IsSet());

			const UE::MTF::E2E::FMTFBackendRequirement Requirement = UE::MTF::E2E::ComputeBackendRequirement(GetDefault<UMTFTopo_CppRenderingSuite>());
			TEST_ASSERT_TRUE(TEXT("Applicability is Agnostic"), Requirement.Applicability == UE::MTF::E2E::EMTFBackendApplicability::Agnostic);
		});

		It(TEXT("keeps C++ rendering on its own client and spreads it to no other"), [this]()
		{
			FMTFEnvBuilder Builder;
			GetDefault<UMTFTopo_CppMultiRenderSuite>()->BuildEffectiveTopology(Builder);

			TEST_REQUIRE_TRUE(TEXT("Three clients resolved"), CountClients(Builder) == 3);

			for (int32 ClientIndex = 0; ClientIndex < 3; ++ClientIndex)
			{
				const FMTFRoleSpec* Client = FindClient(Builder, ClientIndex);
				TEST_REQUIRE_TRUE(*FString::Printf(TEXT("Client %d resolved"), ClientIndex), Client != nullptr);
				TEST_ASSERT_TRUE(*FString::Printf(TEXT("Client %d rendering unchanged by a default hook"), ClientIndex), Client->UsesRendering() == (ClientIndex == 1));
			}
		});

		It(TEXT("resolves a non-rendering client into a config the spawn arg reads as NullRHI"), [this]()
		{
			FMTFEnvBuilder Builder;
			GetDefault<UMTFTopo_CppBackendOnlySuite>()->BuildEffectiveTopology(Builder);

			const FMTFRoleSpec* Client = FindClient(Builder, 0);
			TEST_REQUIRE_TRUE(TEXT("Client 0 resolved"), Client != nullptr);

			const FMTFResolvedRoleConfig Resolved = UE::MTF::E2E::ResolveMTFRoleConfigWithInputs(*Client, FMTFCmdlineDefaults{}, FMTFContentDefaults{}, nullptr);
			TEST_ASSERT_FALSE(TEXT("Resolved config carries no rendering"), Resolved.bRendering);
		});

		It(TEXT("resolves a hook-declared rendering client into the config the worker spawn arg reads"), [this]()
		{
			FMTFEnvBuilder Builder;
			GetDefault<UMTFTopo_ScriptRenderingSuite>()->BuildEffectiveTopology(Builder);

			const FMTFRoleSpec* Client = FindClient(Builder, 0);
			TEST_REQUIRE_TRUE(TEXT("Client 0 resolved"), Client != nullptr);

			const FMTFResolvedRoleConfig ResolvedClient = UE::MTF::E2E::ResolveMTFRoleConfigWithInputs(*Client, FMTFCmdlineDefaults{}, FMTFContentDefaults{}, nullptr);
			TEST_ASSERT_TRUE(TEXT("Resolved client config carries rendering"), ResolvedClient.bRendering);

			const FMTFRoleSpec* Server = FindServer(Builder);
			TEST_REQUIRE_TRUE(TEXT("Server resolved"), Server != nullptr);

			const FMTFResolvedRoleConfig ResolvedServer = UE::MTF::E2E::ResolveMTFRoleConfigWithInputs(*Server, FMTFCmdlineDefaults{}, FMTFContentDefaults{}, nullptr);
			TEST_ASSERT_FALSE(TEXT("Resolved server config never carries rendering"), ResolvedServer.bRendering);
		});

		It(TEXT("reports rendering through the builder overload the setup path uses"), [this]()
		{
			FMTFEnvBuilder RenderingBuilder;
			GetDefault<UMTFTopo_DeclaredSuite>()->BuildEffectiveTopology(RenderingBuilder);
			TEST_ASSERT_TRUE(TEXT("Declared rendering is seen by the skip check"), UE::MTF::E2E::DoesTopologyRequireRendering(RenderingBuilder));

			FMTFEnvBuilder PlainBuilder;
			GetDefault<UMTFTopo_CppBackendSuite>()->BuildEffectiveTopology(PlainBuilder);
			TEST_ASSERT_FALSE(TEXT("A suite declaring no rendering is not flagged"), UE::MTF::E2E::DoesTopologyRequireRendering(PlainBuilder));
		});
	});
}
