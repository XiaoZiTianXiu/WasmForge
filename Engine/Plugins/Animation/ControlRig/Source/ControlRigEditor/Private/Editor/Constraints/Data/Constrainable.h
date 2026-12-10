// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"
#include "GameFramework/Actor.h"
#include "UObject/Object.h"
#include "UObject/SoftObjectPtr.h"
#include "UObject/WeakObjectPtr.h"
#include "Constrainable.generated.h"

/**
 * FControlRig_Constrainable represents the future transformable handle (the child or the parent of a constraint) as a
 * UObject/Socket wrapper. 
 *
 * It is meant to be edited through a custom detail customization (FConstrainableDetails) rather than the default struct
 * layout.
 */
USTRUCT()
struct FControlRig_Constrainable
{
	GENERATED_BODY()

	UPROPERTY()
	TSoftObjectPtr<AActor> Actor = nullptr;

	UPROPERTY()
	TSoftObjectPtr<UObject> Object = nullptr;

	UPROPERTY()
	FName Socket = NAME_None;

	/** @return The constrained actor, or null when unset. */
	AActor* GetActor() const { return Actor.Get(); }
	/** @return The constrained object, or null when unset. */
	UObject* GetObject() const { return Object.Get(); }

	/** Sets the constrained actor. */
	void SetActor(AActor* InActor) { Actor = InActor; }
	/** Sets the constrained object. */
	void SetObject(UObject* InObject) { Object = InObject; }
	
	/** @return Whether any object is set. */
	bool IsSet() const { return Actor != nullptr || Object != nullptr; }
	
	void Reset()
	{
		Actor = nullptr;
		Object = nullptr;
	}

	friend bool operator==(const FControlRig_Constrainable& Left, const FControlRig_Constrainable& Right)
	{
		return Left.Actor == Right.Actor
			&& Left.Object == Right.Object
			&& Left.Socket == Right.Socket;
	}

	friend bool operator!=(const FControlRig_Constrainable& Left, const FControlRig_Constrainable& Right)
	{
		return !(Left == Right);
	}
};

/**
 * FConstrainable is the transient counterpart of FControlRig_Constrainable: the same UObject/Socket wrapper, but held
 * weakly and outside of the UPROPERTY system.
 *
 * The picking widgets and their view models exchange constrainables through this type; it is converted to and from
 * FControlRig_Constrainable when it is read out of or written into the options object.
 */
struct FConstrainable
{
	TWeakObjectPtr<AActor> Actor = nullptr;
	TWeakObjectPtr<UObject> Object = nullptr;
	FName Socket = NAME_None;
};
DECLARE_DELEGATE_RetVal(FConstrainable, FOnGetConstrainable);
