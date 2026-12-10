// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Promises/RigPromiseStore.h"

#include "HAL/IConsoleManager.h"

namespace UE::ControlRig::Promises
{
	static TAutoConsoleVariable<bool> CVarEnablePromises(
		TEXT("ControlRig.Promises.Enable"),
		false,
		TEXT("Enables the Promise system"));

	bool ArePromisesEnabled()
	{
		return CVarEnablePromises.GetValueOnAnyThread();
	}
}

bool FRigPromiseStore::ArePromisesEqual(const FRigPromiseStore& InOther) const
{
	const auto ArePromiseArraysIdentical = [](const TArray<FRigPromise>& FirstArray, const TArray<FRigPromise>& SecondArray)
		{
			if (FirstArray.Num() != SecondArray.Num())
			{
				return false;
			}

			// A store carries no meaningful order, so each promise is matched off rather than compared by index.
			TArray<FRigPromise> Unmatched(SecondArray);
			for (const FRigPromise& FirstPromise : FirstArray)
			{
				if (Unmatched.RemoveSingle(FirstPromise) == 0)
				{
					return false;
				}
			}

			return true;
		};

	return
		ArePromiseArraysIdentical(TenablePromises, InOther.TenablePromises) &&
		ArePromiseArraysIdentical(UntenablePromises, InOther.UntenablePromises);
}

#if WITH_EDITOR
void FRigPromiseStore::SetPromises(
	const TArray<FRigPromise>& InTenablePromises,
	const TArray<FRigPromise>& InUntenablePromises)
{
	TenablePromises = InTenablePromises;
	UntenablePromises = InUntenablePromises;

#if WITH_EDITORONLY_DATA
	EnumAddFlags(Flags, ERigPromiseStoreFlags::CRP_Initialized);
#endif
}
#endif
