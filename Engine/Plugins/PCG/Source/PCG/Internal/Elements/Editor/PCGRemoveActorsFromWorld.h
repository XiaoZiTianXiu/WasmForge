// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "PCGSettings.h"
#include "Metadata/PCGAttributePropertySelector.h"

#include "PCGRemoveActorsFromWorld.generated.h"

#define UE_API PCG_API

/**
 * Removes actors from the world based on actor references stored in point data or param data.
 * The actor reference attribute defaults to the standard PCG actor reference attribute used by
 * data assets, spawn actor nodes, etc.
 */
UCLASS(MinimalAPI, BlueprintType, ClassGroup = (Procedural))
class UPCGRemoveActorsFromWorldSettings : public UPCGSettings
{
	GENERATED_BODY()

public:
	UE_API UPCGRemoveActorsFromWorldSettings();

	//~Begin UPCGSettings interface
#if WITH_EDITOR
	virtual FName GetDefaultNodeName() const override { return FName(TEXT("RemoveActorsFromWorld")); }
	UE_API virtual FText GetDefaultNodeTitle() const override;
	UE_API virtual FText GetNodeTooltipText() const override;
#endif // WITH_EDITOR
	UE_API virtual TArray<FPCGPinProperties> InputPinProperties() const override;
	UE_API virtual TArray<FPCGPinProperties> OutputPinProperties() const override;
	//~End UPCGSettings interface

protected:
	UE_API virtual FPCGElementPtr CreateElement() const override;

public:
	/** Attribute to read actor references from. Accepts both point data and param data.
	 *  Defaults to the standard PCG actor reference attribute. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Settings, meta = (PCG_Overridable))
	FPCGAttributePropertyInputSelector ActorReferenceAttribute;

	/** Silence warnings logged when a referenced actor cannot be found in the world.
	 *  An actor may be absent because it was already deleted, is not loaded, or the reference is stale. */
	UPROPERTY(BlueprintReadWrite, EditAnywhere, Category = Settings, AdvancedDisplay, meta = (PCG_Overridable))
	bool bSilenceActorNotFoundWarnings = false;
};

class FPCGRemoveActorsFromWorldElement : public IPCGElement
{
public:
	// Interacting with actors in the world must be done on the main thread.
	virtual bool CanExecuteOnlyOnMainThread(FPCGContext* Context) const override { return true; }
	// This node has world side-effects and must not be cached.
	virtual bool IsCacheable(const UPCGSettings* InSettings) const override { return false; }
protected:
	UE_API virtual bool ExecuteInternal(FPCGContext* Context) const override;
	virtual bool SupportsBasePointDataInputs(FPCGContext* InContext) const override { return true; }
};

#undef UE_API
