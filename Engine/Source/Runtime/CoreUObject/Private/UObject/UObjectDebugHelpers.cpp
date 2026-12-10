// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "UObject/UObjectDebugHelpers.h"

#if !UE_BUILD_SHIPPING

#include "Misc/Guid.h"
#include "Modules/VisualizerDebuggingState.h"

// -------------------------------------------------------------------------
// JSON Stringify — via callback registered by JsonObjectGraph on startup
// -------------------------------------------------------------------------

static FUObjectDebugHelpers::FStringifyFn GStringifyFn = nullptr;

void FUObjectDebugHelpers::RegisterStringify(FStringifyFn Fn)
{
	GStringifyFn = Fn;
}

FUtf8String FUObjectDebugHelpers::StringifyUObject(const UObject* Obj)
{
	if (GStringifyFn)
	{
		return GStringifyFn(Obj);
	}
	return FUtf8String{};
}

// -------------------------------------------------------------------------
// Registration — called by system modules to expose singletons to natvis.
//
// Pointers are published via UE::Core::FVisualizerDebuggingState::Assign
// (the per-DLL GDebuggingState symbol) so natvis can locate them by GUID
// without us having to add new global symbols.
// -------------------------------------------------------------------------

// f7ed3f87-d2e3-4e61-b3d3-5ff28ff2b00c
static constexpr FGuid GPropertyBagRepoNatvisGuid       (0xf7ed3f87, 0xd2e34e61, 0xb3d35ff2, 0x8ff2b00c);
// 1f3210ec-90ec-4814-92e6-4d2bccbef191
static constexpr FGuid GOverridableManagerNatvisGuid    (0x1f3210ec, 0x90ec4814, 0x92e64d2b, 0xccbef191);

static void* GPropertyBagRepoCache = nullptr;

void FUObjectDebugHelpers::RegisterPropertyBagRepo(void* Repo)
{
	GPropertyBagRepoCache = Repo;
	(void)UE::Core::FVisualizerDebuggingState::Assign(GPropertyBagRepoNatvisGuid, Repo);
}

void FUObjectDebugHelpers::RegisterOverridableManager(void* Mgr)
{
	(void)UE::Core::FVisualizerDebuggingState::Assign(GOverridableManagerNatvisGuid, Mgr);
}

// -------------------------------------------------------------------------
// IDO Lookup
// -------------------------------------------------------------------------

#if WITH_EDITORONLY_DATA

#include "UObject/PropertyBagRepository.h"

UObject* FUObjectDebugHelpers::FindIDO(const UObject* Obj)
{
	if (!Obj || !GPropertyBagRepoCache)
	{
		return nullptr;
	}
	UE::FPropertyBagRepository* Repo = static_cast<UE::FPropertyBagRepository*>(GPropertyBagRepoCache);
	return Repo->FindInstanceDataObject(Obj);
}

#endif // WITH_EDITORONLY_DATA

#endif // !UE_BUILD_SHIPPING
