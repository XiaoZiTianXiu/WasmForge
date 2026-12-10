// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Chaos/RigidParticleControlFlags.h"

#include "Chaos/ChaosArchive.h"

#include "Containers/UnrealString.h"

namespace Chaos
{
	FString FRigidParticleControlFlags::ToString() const
	{
		return FString::Printf(TEXT("0x%x"), Bits);
	}

	FChaosArchive& operator<<(FChaosArchive& Ar, FRigidParticleControlFlags& Flags)
	{
		Ar << Flags.Bits;
		return Ar;
	}
}