// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MTFProjectDefaultsResolverTests.h"

#include "E2E/MTFEnv.h"
#include "E2E/MTFProjectSettings.h"
#include "GameFramework/GameModeBase.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(MTFProjectDefaultsResolverTests)

using UE::MTF::E2E::ResolveMTFRoleConfigWithInputs;

namespace
{
	FMTFRoleSpec MakeServerSpec()
	{
		FMTFEnvBuilder Builder;
		Builder.RequireServer();
		return Builder.GetRoles()[0];
	}
}

void UMTFProjectDefaultsResolverSpec::Define()
{
	Describe(TEXT("MTF role-config resolver"), [this]()
	{
		It(TEXT("returns framework defaults when no layers are populated"), [this]()
		{
			const FMTFRoleSpec Spec = MakeServerSpec();

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec,
				FMTFCmdlineDefaults{},
				FMTFContentDefaults{},
				nullptr);

			TEST_ASSERT_EQUAL_STRING(TEXT("Map"), Resolved.Map, FString(TEXT("/Engine/Maps/Entry")));
			TEST_ASSERT_TRUE(TEXT("GameMode is AGameModeBase"), Resolved.GameMode.Get() == AGameModeBase::StaticClass());
		});

		It(TEXT("uses spec Map override when set"), [this]()
		{
			FMTFEnvBuilder Builder;
			Builder.RequireServer().WithMap(TEXT("/Game/Test/CustomMap"));
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, FMTFCmdlineDefaults{}, FMTFContentDefaults{}, nullptr);

			TEST_ASSERT_EQUAL_STRING(TEXT("Map"), Resolved.Map, FString(TEXT("/Game/Test/CustomMap")));
		});

		It(TEXT("uses spec GameMode override when set"), [this]()
		{
			FMTFEnvBuilder Builder;
			Builder.RequireServer().WithGameMode(AGameModeBase::StaticClass());
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, FMTFCmdlineDefaults{}, FMTFContentDefaults{}, nullptr);

			TEST_ASSERT_TRUE(TEXT("GameMode is AGameModeBase"), Resolved.GameMode.Get() == AGameModeBase::StaticClass());
		});

		It(TEXT("uses project setting DefaultMap when spec is empty"), [this]()
		{
			UModularTestFrameworkProjectSettings* Settings = NewObject<UModularTestFrameworkProjectSettings>();
			Settings->DefaultMap = FSoftObjectPath(TEXT("/Engine/Maps/Entry.Entry"));

			FMTFEnvBuilder Builder;
			Builder.RequireServer();
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, FMTFCmdlineDefaults{}, FMTFContentDefaults{}, Settings);

			TEST_ASSERT_EQUAL_STRING(TEXT("Map"), Resolved.Map, FString(TEXT("/Engine/Maps/Entry")));
		});

		It(TEXT("spec override beats project setting"), [this]()
		{
			UModularTestFrameworkProjectSettings* Settings = NewObject<UModularTestFrameworkProjectSettings>();
			Settings->DefaultMap = FSoftObjectPath(TEXT("/Game/Project/Map.Map"));

			FMTFEnvBuilder Builder;
			Builder.RequireServer().WithMap(TEXT("/Game/Test/SpecMap"));
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, FMTFCmdlineDefaults{}, FMTFContentDefaults{}, Settings);

			TEST_ASSERT_EQUAL_STRING(TEXT("Map"), Resolved.Map, FString(TEXT("/Game/Test/SpecMap")));
		});

		It(TEXT("content default beats project setting"), [this]()
		{
			UModularTestFrameworkProjectSettings* Settings = NewObject<UModularTestFrameworkProjectSettings>();
			Settings->DefaultMap = FSoftObjectPath(TEXT("/Game/Project/Map.Map"));

			FMTFContentDefaults Content;
			Content.Map = FSoftObjectPath(TEXT("/Game/Content/IslandMap.IslandMap"));

			FMTFEnvBuilder Builder;
			Builder.RequireServer();
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, FMTFCmdlineDefaults{}, Content, Settings);

			TEST_ASSERT_EQUAL_STRING(TEXT("Map"), Resolved.Map, FString(TEXT("/Game/Content/IslandMap")));
		});

		It(TEXT("content default with only Map falls through to project setting for GameMode"), [this]()
		{
			UModularTestFrameworkProjectSettings* Settings = NewObject<UModularTestFrameworkProjectSettings>();
			Settings->DefaultGameMode = FSoftClassPath(AGameModeBase::StaticClass());

			FMTFContentDefaults Content;
			Content.Map = FSoftObjectPath(TEXT("/Engine/Maps/Entry.Entry"));

			FMTFEnvBuilder Builder;
			Builder.RequireServer();
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, FMTFCmdlineDefaults{}, Content, Settings);

			TEST_ASSERT_EQUAL_STRING(TEXT("Map"), Resolved.Map, FString(TEXT("/Engine/Maps/Entry")));
			TEST_ASSERT_TRUE(TEXT("GameMode is AGameModeBase"), Resolved.GameMode.Get() == AGameModeBase::StaticClass());
		});

		It(TEXT("cmdline Map override beats project setting"), [this]()
		{
			UModularTestFrameworkProjectSettings* Settings = NewObject<UModularTestFrameworkProjectSettings>();
			Settings->DefaultMap = FSoftObjectPath(TEXT("/Game/Project/Map.Map"));

			FMTFCmdlineDefaults Cmdline;
			Cmdline.Map = FString(TEXT("/Game/Cmdline/Override.Override"));

			FMTFEnvBuilder Builder;
			Builder.RequireServer();
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, Cmdline, FMTFContentDefaults{}, Settings);

			TEST_ASSERT_EQUAL_STRING(TEXT("Map"), Resolved.Map, FString(TEXT("/Game/Cmdline/Override")));
		});

		It(TEXT("UseFrameworkDefaults forces fall-through to framework defaults"), [this]()
		{
			UModularTestFrameworkProjectSettings* Settings = NewObject<UModularTestFrameworkProjectSettings>();
			Settings->DefaultMap = FSoftObjectPath(TEXT("/Game/Project/Map.Map"));

			FMTFContentDefaults Content;
			Content.Map = FSoftObjectPath(TEXT("/Game/Content/IslandMap.IslandMap"));

			FMTFCmdlineDefaults Cmdline;
			Cmdline.bUseFrameworkDefaults = true;

			FMTFEnvBuilder Builder;
			Builder.RequireServer();
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, Cmdline, Content, Settings);

			TEST_ASSERT_EQUAL_STRING(TEXT("Map"), Resolved.Map, FString(TEXT("/Engine/Maps/Entry")));
			TEST_ASSERT_TRUE(TEXT("GameMode is AGameModeBase"), Resolved.GameMode.Get() == AGameModeBase::StaticClass());
		});

		It(TEXT("UseFrameworkDefaults preserves spec Map but uses framework GameMode default"), [this]()
		{
			FMTFCmdlineDefaults Cmdline;
			Cmdline.bUseFrameworkDefaults = true;

			FMTFEnvBuilder Builder;
			Builder.RequireServer().WithMap(TEXT("/Game/Test/SpecMap"));
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, Cmdline, FMTFContentDefaults{}, nullptr);

			TEST_ASSERT_EQUAL_STRING(TEXT("Map"), Resolved.Map, FString(TEXT("/Game/Test/SpecMap")));
			TEST_ASSERT_TRUE(TEXT("GameMode is AGameModeBase"), Resolved.GameMode.Get() == AGameModeBase::StaticClass());
		});

		It(TEXT("UseFrameworkDefaults does not skip spec override"), [this]()
		{
			FMTFCmdlineDefaults Cmdline;
			Cmdline.bUseFrameworkDefaults = true;

			FMTFEnvBuilder Builder;
			Builder.RequireServer().WithMap(TEXT("/Game/Test/SpecMap"));
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, Cmdline, FMTFContentDefaults{}, nullptr);

			TEST_ASSERT_EQUAL_STRING(TEXT("Map"), Resolved.Map, FString(TEXT("/Game/Test/SpecMap")));
		});

		It(TEXT("WithGameMode(nullptr) falls through to project setting"), [this]()
		{
			UModularTestFrameworkProjectSettings* Settings = NewObject<UModularTestFrameworkProjectSettings>();
			Settings->DefaultGameMode = FSoftClassPath(AGameModeBase::StaticClass());

			FMTFEnvBuilder Builder;
			Builder.RequireServer().WithGameMode(nullptr);
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, FMTFCmdlineDefaults{}, FMTFContentDefaults{}, Settings);

			TEST_ASSERT_TRUE(TEXT("GameMode is AGameModeBase from project setting"), Resolved.GameMode.Get() == AGameModeBase::StaticClass());
		});

		It(TEXT("cmdline GameMode override beats project setting"), [this]()
		{
			UModularTestFrameworkProjectSettings* Settings = NewObject<UModularTestFrameworkProjectSettings>();
			Settings->DefaultGameMode = FSoftClassPath(TEXT("/Script/Engine.GameSession"));

			FMTFCmdlineDefaults Cmdline;
			Cmdline.GameModePath = FString(TEXT("/Script/Engine.GameModeBase"));

			FMTFEnvBuilder Builder;
			Builder.RequireServer();
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, Cmdline, FMTFContentDefaults{}, Settings);

			TEST_ASSERT_TRUE(TEXT("GameMode is AGameModeBase (from cmdline)"), Resolved.GameMode.Get() == AGameModeBase::StaticClass());
		});

		It(TEXT("cmdline Map override beats content default"), [this]()
		{
			FMTFContentDefaults Content;
			Content.Map = FSoftObjectPath(TEXT("/Game/Content/IslandMap.IslandMap"));

			FMTFCmdlineDefaults Cmdline;
			Cmdline.Map = FString(TEXT("/Game/Cmdline/Override.Override"));

			FMTFEnvBuilder Builder;
			Builder.RequireServer();
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, Cmdline, Content, nullptr);

			TEST_ASSERT_EQUAL_STRING(TEXT("Map"), Resolved.Map, FString(TEXT("/Game/Cmdline/Override")));
		});

		It(TEXT("content GameMode beats project setting"), [this]()
		{
			UModularTestFrameworkProjectSettings* Settings = NewObject<UModularTestFrameworkProjectSettings>();
			Settings->DefaultMap = FSoftObjectPath(TEXT("/Game/Project/Map.Map"));
			Settings->DefaultGameMode = FSoftClassPath(TEXT("/Script/Engine.GameSession"));

			FMTFContentDefaults Content;
			Content.GameMode = FSoftClassPath(AGameModeBase::StaticClass());

			FMTFEnvBuilder Builder;
			Builder.RequireServer();
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, FMTFCmdlineDefaults{}, Content, Settings);

			TEST_ASSERT_EQUAL_STRING(TEXT("Map (from project, content didn't set it)"), Resolved.Map, FString(TEXT("/Game/Project/Map")));
			TEST_ASSERT_TRUE(TEXT("GameMode is AGameModeBase from content"), Resolved.GameMode.Get() == AGameModeBase::StaticClass());
		});

		It(TEXT("normalizes project Map path to package form"), [this]()
		{
			UModularTestFrameworkProjectSettings* Settings = NewObject<UModularTestFrameworkProjectSettings>();
			Settings->DefaultMap = FSoftObjectPath(TEXT("/Game/SomePath/MyMap.MyMap"));

			FMTFEnvBuilder Builder;
			Builder.RequireServer();
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, FMTFCmdlineDefaults{}, FMTFContentDefaults{}, Settings);

			TEST_ASSERT_EQUAL_STRING(TEXT("Map is package form (no asset suffix)"), Resolved.Map, FString(TEXT("/Game/SomePath/MyMap")));
		});

		It(TEXT("cmdline GameMode TryLoadClass failure falls through to framework default"), [this]()
		{
			FMTFCmdlineDefaults Cmdline;
			Cmdline.GameModePath = FString(TEXT("/Game/Does/Not/Exist.Exist_C"));

			FMTFEnvBuilder Builder;
			Builder.RequireServer();
			const FMTFRoleSpec& Spec = Builder.GetRoles()[0];

			const FMTFResolvedRoleConfig Resolved = ResolveMTFRoleConfigWithInputs(
				Spec, Cmdline, FMTFContentDefaults{}, nullptr);

			TEST_ASSERT_TRUE(TEXT("GameMode falls through to AGameModeBase"), Resolved.GameMode.Get() == AGameModeBase::StaticClass());
		});
	});
}
