// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "FXCommon.h"

#include "Misc/DelayedAutoRegister.h"
#include "Modules/ModuleManager.h"
#include "UObject/Class.h"
#include "UObject/Object.h"
#include "UObject/UObjectGlobals.h"

FEngineFXDelegates::FOnUpdateParticleMemoryStats FEngineFXDelegates::OnUpdateParticleMemoryStats;
FEngineFXDelegates::FOnDrawFXSystemHelpers FEngineFXDelegates::OnDrawFXSystemHelpers;

namespace UE::FX::Private
{
	struct FCascadeClassCache
	{
		UClass* ParticleSystem = nullptr;
		UClass* ParticleSystemComponent = nullptr;
		UClass* ParticleModule = nullptr;
		UClass* Emitter = nullptr;
		UClass* ParticleEventManager = nullptr;
		bool bResolved = false;
	};

	static FCascadeClassCache GCache;
	static bool bSafeToSeal = false;

	static void ResolveIfNeeded()
	{
		if (!GCache.bResolved)
		{
			GCache.ParticleSystem          = FindObject<UClass>(nullptr, TEXT("/Script/CascadeRuntime.ParticleSystem"));
			GCache.ParticleSystemComponent = FindObject<UClass>(nullptr, TEXT("/Script/CascadeRuntime.ParticleSystemComponent"));
			GCache.ParticleModule          = FindObject<UClass>(nullptr, TEXT("/Script/CascadeRuntime.ParticleModule"));
			GCache.Emitter                 = FindObject<UClass>(nullptr, TEXT("/Script/CascadeRuntime.Emitter"));
			GCache.ParticleEventManager    = FindObject<UClass>(nullptr, TEXT("/Script/CascadeRuntime.ParticleEventManager"));
			GCache.bResolved = bSafeToSeal;
		}
	}
}

UClass* FCascadeTypeLookup::GetParticleSystemClass()
{
	UE::FX::Private::ResolveIfNeeded();
	return UE::FX::Private::GCache.ParticleSystem;
}

UClass* FCascadeTypeLookup::GetParticleSystemComponentClass()
{
	UE::FX::Private::ResolveIfNeeded();
	return UE::FX::Private::GCache.ParticleSystemComponent;
}

UClass* FCascadeTypeLookup::GetParticleModuleClass()
{
	UE::FX::Private::ResolveIfNeeded();
	return UE::FX::Private::GCache.ParticleModule;
}

UClass* FCascadeTypeLookup::GetEmitterClass()
{
	UE::FX::Private::ResolveIfNeeded();
	return UE::FX::Private::GCache.Emitter;
}

UClass* FCascadeTypeLookup::GetParticleEventManagerClass()
{
	UE::FX::Private::ResolveIfNeeded();
	return UE::FX::Private::GCache.ParticleEventManager;
}

bool FCascadeTypeLookup::IsParticleSystem(const UObject* Object)
{
	UClass* Class = GetParticleSystemClass();
	return Object != nullptr && Class != nullptr && Object->IsA(Class);
}

bool FCascadeTypeLookup::IsParticleSystemComponent(const UObject* Object)
{
	UClass* Class = GetParticleSystemComponentClass();
	return Object != nullptr && Class != nullptr && Object->IsA(Class);
}

bool FCascadeTypeLookup::IsParticleModule(const UObject* Object)
{
	UClass* Class = GetParticleModuleClass();
	return Object != nullptr && Class != nullptr && Object->IsA(Class);
}

bool FCascadeTypeLookup::IsEmitter(const UObject* Object)
{
	UClass* Class = GetEmitterClass();
	return Object != nullptr && Class != nullptr && Object->IsA(Class);
}

bool FCascadeTypeLookup::IsParticleEventManager(const UObject* Object)
{
	UClass* Class = GetParticleEventManagerClass();
	return Object != nullptr && Class != nullptr && Object->IsA(Class);
}

void FCascadeTypeLookup::InvalidateCache()
{
	UE::FX::Private::GCache = UE::FX::Private::FCascadeClassCache{};
}

void FCascadeTypeLookup::OnModulesChanged(FName ModuleName, EModuleChangeReason Reason)
{
	static const FName CascadeRuntimeName(TEXT("CascadeRuntime"));
	if (ModuleName == CascadeRuntimeName && (Reason == EModuleChangeReason::ModuleLoaded || Reason == EModuleChangeReason::ModuleUnloaded))
	{
		InvalidateCache();
	}
}

struct FCascadeTypeLookupRegistration
{
	FCascadeTypeLookupRegistration()
		: DelayedRegister(EDelayedRegisterRunPhase::EndOfEngineInit, &FCascadeTypeLookupRegistration::Register)
	{
	}

	static void Register()
	{
		UE::FX::Private::bSafeToSeal = true;
		FModuleManager::Get().OnModulesChanged().AddStatic(&FCascadeTypeLookup::OnModulesChanged);
	}

	FDelayedAutoRegisterHelper DelayedRegister;
};

static FCascadeTypeLookupRegistration GFXCommonCascadeLookupRegistration;
