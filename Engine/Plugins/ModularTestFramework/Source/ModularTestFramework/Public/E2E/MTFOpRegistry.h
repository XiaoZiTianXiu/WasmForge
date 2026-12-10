// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Templates/PimplPtr.h"
#include "UObject/Object.h"

#include "E2E/MTFActorHandle.h"
#include "E2E/MTFObjectHandle.h"

#include "MTFOpRegistry.generated.h"

class AActor;
class UMTFClientRole;
class UMTFClientRole_Remote;
class UMTFServerRole;
class UMTFServerRole_Remote;
class UWorld;
struct FMTFOpTransport;

namespace UE::MTF
{
	// Grants macro-emitted dispatch code access to the handler's Transport field without
	// exposing GetTransport() on the public surface.
	struct FMTFOpHandlerTransportAccess;
}

// Abstract bases for MTF op handlers. Authors subclass and declare UFUNCTION ops via
// MTF_DEFINE_SERVER_OPERATION / MTF_DEFINE_CLIENT_OPERATION (and their _VOID variants)
// in MTFOpMacros.h, plus a private <Name>_Impl declaration with the same signature.
// The stub branches on IsProxyMode(): non-proxy calls <Name>_Impl locally, proxy
// marshals and ships over the wire.
//
//   UCLASS()
//   class UMyOps : public UMTFServerOpHandler
//   {
//       GENERATED_BODY()
//   public:
//       UFUNCTION(BlueprintCallable) int32 DoThing(int32 X);  // stub (macro-emitted)
//   private:
//       int32 DoThing_Impl(int32 X);                          // author-written
//   };

UCLASS(Abstract, MinimalAPI)
class UMTFServerOpHandler : public UObject
{
	GENERATED_BODY()

	friend class UMTFServerRole;
	friend class UMTFServerRole_Remote;
	friend struct UE::MTF::FMTFOpHandlerTransportAccess;

public:
	virtual ~UMTFServerOpHandler() = default;

	// UFUNCTION calls (Python @unreal.ufunction, Verse, BP) route through the wire here when IsProxyMode(); direct C++ calls bypass ProcessEvent entirely.
	MODULARTESTFRAMEWORK_API virtual void ProcessEvent(UFunction* Function, void* Parms) override;

	MODULARTESTFRAMEWORK_API UWorld* GetHandlerWorld() const;

	// True on the controller side when dispatch marshals over the wire.
	bool IsProxyMode() const { return Transport.IsValid(); }

	// Override to true for handlers that accumulate state across tests in a suite
	// (spawn registries, fixtures). Default handlers are dropped each suite.
	virtual bool ShouldPersistPerSuite() const { return false; }

	// Convenience wrappers around Handle.Resolve<T>(GetHandlerWorld()) for use inside _Impl
	// bodies. Named with the `InWorld` suffix so a derived UFUNCTION named `ResolveActor`
	// can't shadow the template.
	template <typename T>
	T* ResolveActorInWorld(const FActorHandle& Handle) const
	{
		return Handle.Resolve<T>(GetHandlerWorld());
	}

	template <typename T>
	T* ResolveObjectInWorld(const FMTFObjectHandle& Handle) const
	{
		return Handle.Resolve<T>(GetHandlerWorld());
	}

protected:
	MODULARTESTFRAMEWORK_API void SetHandlerWorld(UWorld* InWorld);
	MODULARTESTFRAMEWORK_API void ConfigureAsProxy(TPimplPtr<FMTFOpTransport> InTransport);
	// Called by the role's DropAllHandlers before HandlerInstances is reset; cached test-side
	// handler refs that survive the drop won't dispatch through a freed FMTFWireSession*.
	MODULARTESTFRAMEWORK_API void ClearTransport();

private:
	UPROPERTY(Transient)
	TWeakObjectPtr<UWorld> HandlerWorld;

	// True once SetHandlerWorld has been called. Prevents GetHandlerWorld() from falling back
	// to GWorld when the staged PIE world was destroyed (weak ptr expired) - that would return
	// the editor world silently. Only un-staged handlers use the GWorld fallback.
	bool bHandlerWorldStaged = false;

	TPimplPtr<FMTFOpTransport> Transport;
};

UCLASS(Abstract, MinimalAPI)
class UMTFClientOpHandler : public UObject
{
	GENERATED_BODY()

	friend class UMTFClientRole;
	friend class UMTFClientRole_Remote;
	friend struct UE::MTF::FMTFOpHandlerTransportAccess;

public:
	virtual ~UMTFClientOpHandler() = default;

	MODULARTESTFRAMEWORK_API virtual void ProcessEvent(UFunction* Function, void* Parms) override;

	MODULARTESTFRAMEWORK_API UWorld* GetHandlerWorld() const;

	bool IsProxyMode() const { return Transport.IsValid(); }

	virtual bool ShouldPersistPerSuite() const { return false; }

	template <typename T>
	T* ResolveActorInWorld(const FActorHandle& Handle) const
	{
		return Handle.Resolve<T>(GetHandlerWorld());
	}

	template <typename T>
	T* ResolveObjectInWorld(const FMTFObjectHandle& Handle) const
	{
		return Handle.Resolve<T>(GetHandlerWorld());
	}

protected:
	MODULARTESTFRAMEWORK_API void SetHandlerWorld(UWorld* InWorld);
	MODULARTESTFRAMEWORK_API void ConfigureAsProxy(TPimplPtr<FMTFOpTransport> InTransport);
	MODULARTESTFRAMEWORK_API void ClearTransport();

private:
	UPROPERTY(Transient)
	TWeakObjectPtr<UWorld> HandlerWorld;

	bool bHandlerWorldStaged = false;

	TPimplPtr<FMTFOpTransport> Transport;
};

// Editor-side op handler; controller-only, no wire dispatch.
UCLASS(Abstract, MinimalAPI)
class UMTFEditorOpHandler : public UObject
{
	GENERATED_BODY()

	friend class UMTFEnv;

public:
	UFUNCTION(BlueprintCallable, Category = "MTF|E2E")
	MODULARTESTFRAMEWORK_API UWorld* GetEditorWorld() const;

	virtual bool ShouldPersistPerSuite() const { return false; }

	template <typename T>
	T* ResolveActorInWorld(const FActorHandle& Handle) const
	{
		return Handle.Resolve<T>(GetEditorWorld());
	}

	template <typename T>
	T* ResolveObjectInWorld(const FMTFObjectHandle& Handle) const
	{
		return Handle.Resolve<T>(GetEditorWorld());
	}
};
