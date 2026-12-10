// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MovementBaseInterface.h"

#include "HAL/IConsoleManager.h"
#include "IPhysicsComponent.h"
#include "Engine/HitResult.h"
#include "PhysicsEngine/BodyInstance.h"

DEFINE_LOG_CATEGORY_STATIC(LogCharacterMovementBase, Log, All);

namespace MovementBaseInterfaceCVars
{
	static bool bValidateBodyInstanceOwnerObject = true;
	static FAutoConsoleVariableRef CVarValidateBodyInstanceOwnerObject(
		TEXT("p.MovementBase.ValidateBodyInstanceOwnerObject"),
		bValidateBodyInstanceOwnerObject,
		TEXT("If true, FMovementBaseInterfaceData::IsValid() also verifies the UObject backing the body instance owner ")
		TEXT("has not been destroyed (guards against dangling IPhysicsBodyInstanceOwner, e.g. a GC'd verse::rigid_body). ")
		TEXT("Set to 0 to disable and restore legacy behavior."),
		ECVF_Default);

	static bool bVerifyPhysicsActorForMovementBaseIsValidChecks = true;
	FAutoConsoleVariableRef CVarVerifyPhysicsActorForMovementBaseIsValidChecks(
		TEXT("p.MovementBase.VerifyPhysicsActorForMovementBaseIsValidChecks"),
		bVerifyPhysicsActorForMovementBaseIsValidChecks,
		TEXT("If true, FMovementBaseInterfaceData::IsValid() will validate physics actor in addition to movement base data. Note: This is some extra safety for a bug workaround. There are no anticipated cases where this should be turned off."),
		ECVF_Default);
}

FMovementBaseInterfaceData::FMovementBaseInterfaceData()
	: PhysicsObjectOwner(nullptr)
	, BodyInstanceOwner(nullptr)
{
}

FMovementBaseInterfaceData::FMovementBaseInterfaceData(const FMovementBaseInterfaceData* OtherMovementBaseData)
{
	if (OtherMovementBaseData)
	{
		BodyInstanceOwner = OtherMovementBaseData->BodyInstanceOwner;
		BodyInstanceOwnerObject = OtherMovementBaseData->BodyInstanceOwnerObject;
		PhysicsObjectOwner = OtherMovementBaseData->PhysicsObjectOwner;
	}
	else
	{
		BodyInstanceOwner = nullptr;
		BodyInstanceOwnerObject = nullptr;
		PhysicsObjectOwner = nullptr;
	}
}

FMovementBaseInterfaceData::FMovementBaseInterfaceData(TObjectPtr<UObject> PhysicsObjectOwner)
{
	Set(PhysicsObjectOwner);
}

FMovementBaseInterfaceData::FMovementBaseInterfaceData(TObjectPtr<UObject> PhysicsObjectOwner, IPhysicsBodyInstanceOwner* PhysicsBodyInstanceOwner)
	: PhysicsObjectOwner(PhysicsObjectOwner)
	, BodyInstanceOwner(PhysicsBodyInstanceOwner)
	, BodyInstanceOwnerObject(PhysicsBodyInstanceOwner ? PhysicsBodyInstanceOwner->GetSourceObject() : nullptr)
{
}

bool FMovementBaseInterfaceData::operator==(const FMovementBaseInterfaceData& Other) const
{
	return PhysicsObjectOwner == Other.PhysicsObjectOwner && BodyInstanceOwner == Other.BodyInstanceOwner;
}

bool FMovementBaseInterfaceData::operator!=(const FMovementBaseInterfaceData& Other) const
{
	return !(FMovementBaseInterfaceData::operator==(Other));
}

bool FMovementBaseInterfaceData::IsValid() const
{
	const bool bBodyInstanceOwnerObjectValid =
		!MovementBaseInterfaceCVars::bValidateBodyInstanceOwnerObject
		|| BodyInstanceOwnerObject.IsExplicitlyNull()
		|| BodyInstanceOwnerObject.IsValid();

	const bool bHasValidMovementBaseData = PhysicsObjectOwner.IsValid() && BodyInstanceOwner != nullptr && bBodyInstanceOwnerObjectValid;
	
	if (MovementBaseInterfaceCVars::bVerifyPhysicsActorForMovementBaseIsValidChecks)
	{
		if (bHasValidMovementBaseData)
		{
			const FBodyInstance* MovementBaseBodyInstance = BodyInstanceOwner->GetBodyInstance();
			if (MovementBaseBodyInstance && MovementBaseBodyInstance->IsValidBodyInstance())
			{
				return true;
			}
			
			if (const Chaos::FPhysicsObject* PhysicsObject = BodyInstanceOwner->GetPhysicsObjectById(0))
			{
				return true;
			}
		}
		
		return false;
	}
	
	return bHasValidMovementBaseData;
}

void FMovementBaseInterfaceData::Clear()
{
	PhysicsObjectOwner = nullptr;
	BodyInstanceOwner = nullptr;
	BodyInstanceOwnerObject = nullptr;
}

void FMovementBaseInterfaceData::Set(TObjectPtr<UObject> NewPhysicsObjectOwner, const IPhysicsBodyInstanceOwner* NewPhysicsBodyInstanceOwner)
{
	PhysicsObjectOwner = NewPhysicsObjectOwner;
	BodyInstanceOwner = NewPhysicsBodyInstanceOwner;
	BodyInstanceOwnerObject = NewPhysicsBodyInstanceOwner ? NewPhysicsBodyInstanceOwner->GetSourceObject() : nullptr;
}

void FMovementBaseInterfaceData::Set(TObjectPtr<UObject> NewPhysicsObjectOwner)
{
	IPhysicsBodyInstanceOwner* NewBodyInstanceOwner = nullptr;
	
	if (NewPhysicsObjectOwner)
	{
		// Todo: Pass along some sort of ID so we can get something useful for objects owning multiple physics objects
		if (IPhysicsBodyInstanceOwnerResolver* PhysicsObjectOwnerResolver = Cast<IPhysicsBodyInstanceOwnerResolver>(NewPhysicsObjectOwner))
		{
			Chaos::FConstPhysicsObjectHandle PhysicsObject = nullptr;
			if (const IPhysicsComponent* PhysicsComponent = Cast<IPhysicsComponent>(NewPhysicsObjectOwner))
			{
				PhysicsObject = PhysicsComponent->GetPhysicsObjectById(0);
			}
				
			NewBodyInstanceOwner = PhysicsObjectOwnerResolver->ResolvePhysicsBodyInstanceOwner(PhysicsObject);
		}
		else
		{
			UE_LOGF(LogCharacterMovementBase, Warning, "%ls: UObject passed into FMovementBaseInterfaceData::Set is expected to implement IPhysicsBodyInstanceOwnerResolver. If the Object passed in implements IPhysicsBodyInstanceOwner directly consider using FMovementBaseInterfaceData::Set(TObjectPtr<UObject> NewPhysicsObjectOwner, const IPhysicsBodyInstanceOwner* NewPhysicsBodyInstanceOwner) instead.", *GetNameSafe(NewPhysicsObjectOwner));
		}
	}
	
	PhysicsObjectOwner = NewPhysicsObjectOwner;
	BodyInstanceOwner = NewBodyInstanceOwner;
	BodyInstanceOwnerObject = NewBodyInstanceOwner ? NewBodyInstanceOwner->GetSourceObject() : nullptr;
}

const IPhysicsBodyInstanceOwner* FMovementBaseInterfaceData::GetBodyInstanceOwner() const
{
	return IsValid() ? BodyInstanceOwner : nullptr;
}

UObject* FMovementBaseInterfaceData::GetMovementBaseObject() const
{
	return IsValid() ? BodyInstanceOwner->GetSourceObject() : nullptr;
}

UObject* FMovementBaseInterfaceData::GetMovementBaseObjectOwner() const
{
	return IsValid() ? BodyInstanceOwner->GetSourceObjectOwner() : nullptr;
}
