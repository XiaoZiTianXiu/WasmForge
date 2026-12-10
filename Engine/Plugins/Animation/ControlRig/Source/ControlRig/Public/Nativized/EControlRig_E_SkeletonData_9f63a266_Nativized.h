// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.

#pragma once

// No CPlusPlusIncludes here, unlike the struct header: an enum's declaration depends on nothing but
// its underlying integral type, so pulling in the rig's unit headers would be pure compile cost.
#include "CoreMinimal.h"
#include "RigVMCore/RigVMNativized.h"

#include "EControlRig_E_SkeletonData_9f63a266_Nativized.generated.h"

// Value compatible nativized enum standing in for the user defined enum '/ControlRig/Modules/E_SkeletonData.E_SkeletonData'.
// Nativized code cannot reference an enum asset's type, so it declares this one and reads the
// asset's bytes as it. The underlying type is the asset's own, which is what makes a struct
// embedding this lay out identically.
// Enumerator names are the asset's own raw names verbatim, which is why they read as NewEnumerator<N>
// with the authored name in the trailing comment: ExportText prints an enum by enumerator name, so
// renaming them would make a nativized rig log a different string than the bytecode one for identical
// data. Values are the asset's verbatim too, because a reordered enumerator would otherwise silently
// repoint values already baked into literals.
// The trailing _MAX the asset always carries is omitted; UHT provides its own.
// ValidateLayout below re-checks the asset at load; a mismatch drops the whole VM back to bytecode.
// RigVMNativized keeps this out of the RigVM type registry, which would otherwise offer it as a
// pin type: every UEnum is registered unless screened.
UENUM(meta=(RigVMNativized))
enum class EControlRig_E_SkeletonData_9f63a266_Nativized : uint8
{
	NewEnumerator0 = 0, // UE5 Mannequin
	NewEnumerator1 = 1, // UE4 Mannequin
	NewEnumerator2 = 2, // Mixamo
	NewEnumerator3 = 3, // AdvancedSkeleton
	NewEnumerator4 = 4, // HumanIK
	NewEnumerator5 = 5, // mGear
	NewEnumerator6 = 6, // Motive
	NewEnumerator7 = 7, // Vicon
	NewEnumerator8 = 8, // XSens
	NewEnumerator9 = 9, // Paragon
};

// Suffixed rather than named for the header the way the struct's namespace is: an enum's header
// base name is the enum's own name, and a namespace cannot share it.
namespace EControlRig_E_SkeletonData_9f63a266_Nativized_Layout
{
	// The size is taken from the nativized enum itself so that it is evaluated in the configuration
	// being compiled, matching the nativized struct check.
	inline bool ValidateLayout()
	{
		static const FRigVMNativizedEnumEnumerator Enumerators[] =
		{
			{ TEXT("NewEnumerator0"), 0 },
			{ TEXT("NewEnumerator1"), 1 },
			{ TEXT("NewEnumerator2"), 2 },
			{ TEXT("NewEnumerator3"), 3 },
			{ TEXT("NewEnumerator4"), 4 },
			{ TEXT("NewEnumerator5"), 5 },
			{ TEXT("NewEnumerator6"), 6 },
			{ TEXT("NewEnumerator7"), 7 },
			{ TEXT("NewEnumerator8"), 8 },
			{ TEXT("NewEnumerator9"), 9 },
		};

		return URigVMNativized::ValidateUserDefinedEnumLayout(
			TEXT("/ControlRig/Modules/E_SkeletonData.E_SkeletonData"),
			TEXT("EUserDefinedEnum_E_SkeletonData_9f63a266"),
			sizeof(EControlRig_E_SkeletonData_9f63a266_Nativized),
			Enumerators);
	}
}
