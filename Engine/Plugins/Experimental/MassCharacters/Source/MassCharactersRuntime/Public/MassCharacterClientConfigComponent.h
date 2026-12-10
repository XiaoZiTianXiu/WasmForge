// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Containers/Map.h"
#include "Delegates/IDelegateInstance.h"
#include "MassCharacterClientConfig.h"
#include "UObject/NameTypes.h"

#include "MassCharacterClientConfigComponent.generated.h"

#define UE_API MASSCHARACTERSRUNTIME_API

class APlayerController;
class IConsoleVariable;

/**
 * Component injected onto every APlayerController via UGameFrameworkComponentManager.
 *
 * Owning client side: subscribes to per-cvar OnChangedDelegate for every registered prefix and
 * pushes the resulting FMassCharacterClientConfig to the server via Server_SetConfig whenever
 * any cvar in that prefix's set changes. Also fires once per known prefix on BeginPlay to seed
 * the server with the initial values.
 *
 * Server side: passive RPC target. The implementation forwards to UMassCharacterSubsystem.
 *
 * Other instances (remote clients): no-op. The component is replicated to its owner only.
 */
UCLASS(MinimalAPI, ClassGroup = MassCharacters, meta = (BlueprintSpawnableComponent))
class UMassCharacterClientConfigComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UE_API UMassCharacterClientConfigComponent();

	// UActorComponent
	UE_API virtual void BeginPlay() override;
	UE_API virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	// ~UActorComponent

private:
	/** Owning-client-only. */
	void PushPrefixConfigToServer(FName Prefix);

	/** Per-cvar OnChangedDelegate trampoline; the binding lambda supplies the owning prefix. */
	void OnCvarChanged(IConsoleVariable* /*unused*/, FName Prefix);

	/** Binds the new prefix's cvars and pushes its initial values to the server. */
	void OnPrefixRegistered();

	void BindCVarsForPrefix(FName Prefix);

	void UnbindAllCVars();

	UFUNCTION(Server, Reliable)
	UE_API void Server_SetConfig(FName Prefix, FMassCharacterClientConfig Config);

	struct FBoundCVar
	{
		// Stable for process lifetime: FMassCharacterCVarRegistry never unregisters cvars. If that
		// ever changes, this pointer must be re-resolved on unregister.
		IConsoleVariable* CVar = nullptr;
		FDelegateHandle Handle;
	};

	/** Per-prefix cvar pointers + delegate handles, indexed parallel to FMassCharacterCVarRegistry::GetFields(). */
	TMap<FName, TArray<FBoundCVar>> BoundCVarsByPrefix;

	FDelegateHandle PrefixRegisteredHandle;
};

#undef UE_API
