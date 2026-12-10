// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Chaos/Real.h"

#include "PhysicsCoreTypes.generated.h"

UENUM()
enum class EChaosSolverTickMode : uint8
{
	Fixed,
	Variable,
	VariableCapped,
	VariableCappedWithTarget,
};

UENUM()
enum class EChaosThreadingMode : uint8
{
	DedicatedThread UMETA(Hidden),
	TaskGraph,
	SingleThread,
	Num UMETA(Hidden),
	Invalid UMETA(Hidden)
};

UENUM()
enum class EChaosBufferMode : uint8
{
	Double,
	Triple,
	Num UMETA(Hidden),
	Invalid UMETA(Hidden)
};

namespace Chaos
{
	template<class T, int>
	class TPBDRigidParticles;
}
typedef Chaos::TPBDRigidParticles<Chaos::FReal, 3> FParticlesType;
