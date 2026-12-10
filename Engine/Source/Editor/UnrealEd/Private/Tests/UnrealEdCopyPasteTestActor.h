// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Components/SceneComponent.h"
#include "GameFramework/Actor.h"
#include "UObject/NameTypes.h"
#include "UObject/Object.h"
#include "UObject/ObjectMacros.h"
#include "UObject/ObjectPtr.h"

#include "UnrealEdCopyPasteTestActor.generated.h"

/** Minimal concrete UObject used as an instance sub-object target in copy/paste tests. */
UCLASS()
class UUnrealEdCopyPasteTestSubobject : public UObject
{
	GENERATED_BODY()

public:
	/** Nested instance sub-object outer'd to this sub-object (not to the owning actor). */
	UPROPERTY(Instanced)
	TObjectPtr<UUnrealEdCopyPasteTestSubobject> NestedSubobject;
};

/**
 * Test-only actor used by the cross-actor sub-object copy/paste test.
 * Owns a default USceneComponent sub-object that peer actors can reference, plus an
 * EditAnywhere reference pointer so paired instances can be wired into a symmetric
 * cross-actor reference graph.
 */
UCLASS(NotPlaceable, HideDropdown, Transient)
class AUnrealEdCopyPasteTestActor : public AActor
{
	GENERATED_BODY()

public:
	AUnrealEdCopyPasteTestActor();

	virtual void PostEditImport() override;
	virtual void PostRegisterAllComponents() override;
	virtual void PreEditChange(FProperty* PropertyAboutToChange) override;

	/** Default sub-object (the actor's RootComponent) that the peer actor references across a paste. */
	UPROPERTY(VisibleAnywhere, Category = "Test")
	TObjectPtr<USceneComponent> TestComponent;

	/** Cross-actor reference to the peer's TestComponent. */
	UPROPERTY(EditAnywhere, Category = "Test")
	TObjectPtr<USceneComponent> ExternalRef;

	/** Instance sub-object created at runtime (not in the constructor); the peer actor references this across a paste. */
	UPROPERTY(Instanced)
	TObjectPtr<UUnrealEdCopyPasteTestSubobject> InstanceSubobject;

	/** Cross-actor reference to the peer's InstanceSubobject. */
	UPROPERTY(EditAnywhere, Category = "Test")
	TObjectPtr<UUnrealEdCopyPasteTestSubobject> ExternalInstanceRef;

	/** Cross-actor reference to the peer's nested sub-object (InstanceSubobject->NestedSubobject). */
	UPROPERTY(EditAnywhere, Category = "Test")
	TObjectPtr<UUnrealEdCopyPasteTestSubobject> ExternalNestedRef;

	/** Tag used by the test to identify the pasted copy of this actor after import. */
	UPROPERTY(EditAnywhere, Category = "Test")
	FName TestTag;

	/** Number of times PostEditImport has fired on this actor. */
	UPROPERTY(Transient)
	int32 PostEditImportCallCount = 0;

	/** RootComponent->IsRegistered() captured at the most recent PostEditImport call. */
	UPROPERTY(Transient)
	bool bRootComponentRegisteredAtLastPostEditImport = false;

	/**
	 * Reset to false on every PreEditChange, flipped true by PostRegisterAllComponents.
	 * Captured at PostEditImport into bPostRegisterFiredBeforeLastPostEditImport.
	 */
	UPROPERTY(Transient)
	bool bPostRegisterFiredSinceLastPreEdit = false;

	/** Snapshot of bPostRegisterFiredSinceLastPreEdit captured at the most recent PostEditImport call. */
	UPROPERTY(Transient)
	bool bPostRegisterFiredBeforeLastPostEditImport = false;
};
