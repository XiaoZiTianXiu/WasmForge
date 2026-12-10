// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

/*=============================================================================
	FXSystemInterface.cpp: Engine-side FFXSystemInterface static dispatch and
	cross-module FX console variables. Cascade-specific FFXSystem lives in
	the CascadeRuntime plugin and registers itself via RegisterDefaultFXSystem.
=============================================================================*/

#include "FXSystem.h"
#include "Particles/FXSystemSet.h"
#include "GPUSortManager.h"
#include "SceneInterface.h"
#include "RenderingThread.h"

namespace FXConsoleVariables
{
	int32 bAllowGPUSorting = true;
	FAutoConsoleVariableRef CVarAllowGPUSorting(
		TEXT("FX.AllowGPUSorting"),
		bAllowGPUSorting,
		TEXT("Allow particles to be sorted on the GPU."),
		ECVF_ReadOnly | ECVF_Preview
		);
}

TMap<FName, FCreateCustomFXSystemDelegate> FFXSystemInterface::CreateCustomFXDelegates;
FCreateDefaultFXSystemDelegate FFXSystemInterface::DefaultFXSystemDelegate;

void FFXSystemInterface::FFXInterfaceDeletor::operator()(FFXSystemInterface* ObjectToDelete) const
{
	ENQUEUE_RENDER_COMMAND(FFXInterfaceDeletor)
	(
		[ObjectToDelete](FRHICommandListImmediate&)
		{
			delete ObjectToDelete;
		}
	);
}

TSharedRef<FFXSystemInterface> FFXSystemInterface::Create(ERHIFeatureLevel::Type InFeatureLevel, FSceneInterface* Scene)
{
	check(Scene);
	EShaderPlatform InShaderPlatform = Scene->GetShaderPlatform();
	// The FGPUSortManager is currently only being used by FFXSystemInterface implementations.
	// Because of this, the lifetime management of the GPUSortManager only consists of a ref counter incremented initially
	// in the gamethread (in this function) and decremented on the renderthread (when the system interfaces are deleted).
	TRefCountPtr<FGPUSortManager> GPUSortManager = new FGPUSortManager(InFeatureLevel);

	TSharedRef<FFXSystemSet> Set = MakeShareable(new FFXSystemSet(GPUSortManager), FFXInterfaceDeletor());
	Scene->SetFXSystem(&Set.Get());
	Set->SetSceneInterface(Scene);
	Set->SetScene((FScene*)Scene);

	if (DefaultFXSystemDelegate.IsBound())
	{
		if (FFXSystemInterface* DefaultFX = DefaultFXSystemDelegate.Execute(InFeatureLevel, InShaderPlatform, GPUSortManager))
		{
			DefaultFX->SetSceneInterface(Scene);
			DefaultFX->SetScene((FScene*)Scene);
			Set->FXSystems.Emplace(MakeShareable(DefaultFX, FFXInterfaceDeletor()));
		}
	}

	for (TMap<FName, FCreateCustomFXSystemDelegate>::TConstIterator It(CreateCustomFXDelegates); It; ++It)
	{
		if (FFXSystemInterface* CustomFX = It.Value().Execute(InFeatureLevel, InShaderPlatform, GPUSortManager))
		{
			CustomFX->SetSceneInterface(Scene);
			CustomFX->SetScene((FScene*)Scene);
			Set->FXSystems.Emplace(MakeShareable(CustomFX, FFXInterfaceDeletor()));
		}
	}

	return Set;
}

void FFXSystemInterface::QueueDestroyGPUSimulation(FFXSystemInterface* FXSystem)
{
	check(FXSystem);
	ENQUEUE_RENDER_COMMAND(FDestroyGPUSimulationCommand)(
		[FXSystem](FRHICommandList& RHICmdList)
	{
		FXSystem->DestroyGPUSimulation();
	});
}

void FFXSystemInterface::MarkPendingKill(FFXSystemInterface* FXSystem)
{
	check(FXSystem);
	FXSystem->OnMarkPendingKill();
}

void FFXSystemInterface::Destroy(FFXSystemInterface* FXSystem)
{
	MarkPendingKill(FXSystem);
}

void FFXSystemInterface::RegisterCustomFXSystem(const FName& InterfaceName, const FCreateCustomFXSystemDelegate& InCreateDelegate)
{
	CreateCustomFXDelegates.Add(InterfaceName, InCreateDelegate);
}

void FFXSystemInterface::UnregisterCustomFXSystem(const FName& InterfaceName)
{
	CreateCustomFXDelegates.Remove(InterfaceName);
}

void FFXSystemInterface::RegisterDefaultFXSystem(const FCreateDefaultFXSystemDelegate& InCreateDelegate)
{
	DefaultFXSystemDelegate = InCreateDelegate;
}

void FFXSystemInterface::UnregisterDefaultFXSystem()
{
	DefaultFXSystemDelegate.Unbind();
}
