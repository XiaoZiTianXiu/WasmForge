// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "ModularSpec.h"

#include "E2E/MTFE2ETest.h"
#include "E2E/ModularTestE2ESuite.h"

#include "MTFEffectiveTopologyTests.generated.h"

// Declares rendering the C++ way and leaves every script hook at its default, so a default hook must not clear it.
UCLASS()
class UMTFTopo_CppRenderingSuite : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
};

// Declares a whole topology through the script-facing hooks alone, the way a Python or Blueprint suite must.
UCLASS()
class UMTFTopo_DeclaredSuite : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual int32 GetDeclaredClientCount_Implementation() const override;
	virtual bool RequiresClientRendering_Implementation(int32 ClientIndex) const override;
	virtual EMTFBackend GetDeclaredBackend_Implementation() const override;
};

// Pins a backend in C++ while the hook asks for the other one.
UCLASS()
class UMTFTopo_CppBackendSuite : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
	virtual EMTFBackend GetDeclaredBackend_Implementation() const override;
};

// Declares a map and game mode through the hooks alone, as a content-only project must.
UCLASS()
class UMTFTopo_DeclaredEnvSuite : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual FString GetDeclaredMap_Implementation() const override;
	virtual TSubclassOf<AGameModeBase> GetDeclaredGameMode_Implementation() const override;
};

// Pins a map on one role in C++ while the hook names another, so the per-role pin must win and the rest still fill.
UCLASS()
class UMTFTopo_CppMapSuite : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
	virtual FString GetDeclaredMap_Implementation() const override;
};

// Pins a backend in C++ and leaves every hook at its default, so a default hook must not clear the pin.
UCLASS()
class UMTFTopo_CppBackendOnlySuite : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
};

// Renders one client of several in C++ with every hook at its default, so a default hook must not clear or spread rendering.
UCLASS()
class UMTFTopo_CppMultiRenderSuite : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
};

// Declares more clients in C++ than the hook asks for, so the hook must not shrink the topology.
UCLASS()
class UMTFTopo_ShrinkGuardSuite : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual void DeclareTopology(FMTFEnvBuilder& Builder) override;
	virtual int32 GetDeclaredClientCount_Implementation() const override;
};

// Rendering MultiProcess topology declared through the reflected hooks only; self-skips under InProcess or with no renderer.
UCLASS()
class UMTFTopo_ScriptRenderingSuite : public UE2EModularTestSuite
{
	GENERATED_BODY()

public:
	virtual bool RequiresClientRendering_Implementation(int32 ClientIndex) const override;
	virtual EMTFBackend GetDeclaredBackend_Implementation() const override;
};

UCLASS()
class UMTFTopo_ScriptRenderingWorkerHasRHI : public UMTFE2ETest
{
	GENERATED_BODY()

public:
	virtual TSubclassOf<UModularTestSuite> GetTestSuite_Implementation() const override;
	virtual void RunTest_E2E_Implementation(UMTFEnv* Env, UMTFServerRole* Server, UMTFClientRole* Client) override;
};

UCLASS()
class UMTFEffectiveTopologySpec : public UModularSpec
{
	GENERATED_BODY()

public:
	virtual void Define() override;
};
