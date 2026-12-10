// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.

#pragma once

#include "CoreMinimal.h"
#include "RigVMCore/RigVMNativized.h"
#include <RigVMCore/RigVMCore.h>
#include <RigVMModule.h>
#include <Units/Hierarchy/RigUnit_ProjectTransformToNewParent.h>
#include <Units/Hierarchy/RigUnit_SetTransform.h>
#include <RigVMFunctions/Execution/RigVMFunction_Sequence.h>
#include <Units/Execution/RigUnit_Item.h>
#include <RigVMFunctions/Math/RigVMFunction_MathBool.h>
#include <RigVMFunctions/RigVMFunction_ControlFlow.h>
#include <Units/Execution/RigUnit_Collection.h>
#include <Units/Execution/RigUnit_Hierarchy.h>
#include <RigVMFunctions/Math/RigVMFunction_MathInt.h>
#include <Units/Execution/RigUnit_RigModules.h>
#include <Units/Hierarchy/RigUnit_GetTransform.h>
#include <RigVMFunctions/Math/RigVMFunction_MathVector.h>
#include <RigVMFunctions/Math/RigVMFunction_MathDouble.h>
#include <RigVMFunctions/Math/RigVMFunction_MathTransform.h>
#include <RigVMFunctions/Math/RigVMFunction_MathBox.h>
#include <RigVMFunctions/Debug/RigVMFunction_DebugTransform.h>
#include <RigVMFunctions/RigVMFunction_Name.h>
#include <Units/Execution/RigUnit_DynamicHierarchy.h>
#include <Units/Hierarchy/RigUnit_Metadata.h>
#include <RigVMFunctions/Math/RigVMFunction_MathFloat.h>
#include <Units/Hierarchy/RigUnit_SetControlColor.h>
#include <Units/Hierarchy/RigUnit_SetControlOffset.h>
#include <Units/Execution/RigUnit_BeginExecution.h>
#include <Units/Execution/RigUnit_PrepareForExecution.h>
#include <Units/Execution/RigUnit_InverseExecution.h>

#include "ControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized.generated.h"

// Layout compatible nativized struct standing in for the user defined struct '/ControlRig/Modules/RootModuleSettings.RootModuleSettings'.
// Nativized code cannot reference a struct asset's type, so it declares this one and reinterprets
// the asset's memory through it. Field names are the asset's own mangled property names, which
// keeps it reflection compatible with the asset - the authored name is in the trailing comment.
// ValidateLayout below re-checks the asset at load; a mismatch drops the whole VM back to bytecode.
// BlueprintInternalUseOnly, not plain USTRUCT: a rig unit's meta=(Input) pin is promoted to
// BlueprintVisible by UHT, which then demands the pin's struct be a BlueprintType - and the asset
// this stands in for always is one. The specifier also sets BlueprintType, while keeping the
// mangled name out of Blueprint's struct pickers.
USTRUCT(BlueprintInternalUseOnly)
struct FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized
{
	GENERATED_BODY()

	FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized() = default;

	UPROPERTY()
	FLinearColor LeftColor_3_60E0FC7C4964D6B4715715982DE2A283 = FLinearColor(ForceInitToZero); // Left Color
	UPROPERTY()
	FLinearColor RightColor_5_67D706DE4B2A6BE69062AC809AB67FC7 = FLinearColor(ForceInitToZero); // Right Color
	UPROPERTY()
	FLinearColor CenterColor_9_451815E74D067531F58F1481A1F1093A = FLinearColor(ForceInitToZero); // Center Color
	UPROPERTY()
	double ControlSize_12_1266EFC440EAC0A0D120DC82EC6819EA = 0.0; // Control Size
	UPROPERTY()
	FName Prefix_20_9FB234E04294BF8728C826BB7A5A144F = NAME_None; // Prefix
	UPROPERTY()
	FName ControlSuffix_38_22656303422ECA15BCBD2B9A8541606C = NAME_None; // Control Suffix
	UPROPERTY()
	FName LeftSideSuffix_23_F8BB44E641ACB29C10E9F987EFD35CD4 = NAME_None; // Left Side Suffix
	UPROPERTY()
	FName RightSideSuffix_24_BE663DAD44EDF30D2B2A25A7CA2C2175 = NAME_None; // Right Side Suffix
	UPROPERTY()
	FVector LeftAxis_52_E98ECC694A393A4B61254D90307E93E4 = FVector::ZeroVector; // Left Axis
	UPROPERTY()
	FVector PrimaryBoneAxis_32_A8D183D54C3B1A8D026751905747D0A4 = FVector::ZeroVector; // Primary Bone Axis
};

namespace ControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized
{
	// Sizes and offsets are taken from the nativized struct itself so that they are evaluated in the
	// configuration being compiled - FName and pointer sizes differ between editor and target
	// builds, so values captured during generation would reject a perfectly good one. Field types
	// have to be captured instead, being the one thing sizes and offsets cannot see change.
	inline bool ValidateLayout()
	{
		static const FRigVMNativizedStructField Fields[] =
		{
			{ TEXT("LeftColor_3_60E0FC7C4964D6B4715715982DE2A283"), STRUCT_OFFSET(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized, LeftColor_3_60E0FC7C4964D6B4715715982DE2A283), TEXT("FLinearColor") },
			{ TEXT("RightColor_5_67D706DE4B2A6BE69062AC809AB67FC7"), STRUCT_OFFSET(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized, RightColor_5_67D706DE4B2A6BE69062AC809AB67FC7), TEXT("FLinearColor") },
			{ TEXT("CenterColor_9_451815E74D067531F58F1481A1F1093A"), STRUCT_OFFSET(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized, CenterColor_9_451815E74D067531F58F1481A1F1093A), TEXT("FLinearColor") },
			{ TEXT("ControlSize_12_1266EFC440EAC0A0D120DC82EC6819EA"), STRUCT_OFFSET(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized, ControlSize_12_1266EFC440EAC0A0D120DC82EC6819EA), TEXT("double") },
			{ TEXT("Prefix_20_9FB234E04294BF8728C826BB7A5A144F"), STRUCT_OFFSET(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized, Prefix_20_9FB234E04294BF8728C826BB7A5A144F), TEXT("FName") },
			{ TEXT("ControlSuffix_38_22656303422ECA15BCBD2B9A8541606C"), STRUCT_OFFSET(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized, ControlSuffix_38_22656303422ECA15BCBD2B9A8541606C), TEXT("FName") },
			{ TEXT("LeftSideSuffix_23_F8BB44E641ACB29C10E9F987EFD35CD4"), STRUCT_OFFSET(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized, LeftSideSuffix_23_F8BB44E641ACB29C10E9F987EFD35CD4), TEXT("FName") },
			{ TEXT("RightSideSuffix_24_BE663DAD44EDF30D2B2A25A7CA2C2175"), STRUCT_OFFSET(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized, RightSideSuffix_24_BE663DAD44EDF30D2B2A25A7CA2C2175), TEXT("FName") },
			{ TEXT("LeftAxis_52_E98ECC694A393A4B61254D90307E93E4"), STRUCT_OFFSET(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized, LeftAxis_52_E98ECC694A393A4B61254D90307E93E4), TEXT("FVector") },
			{ TEXT("PrimaryBoneAxis_32_A8D183D54C3B1A8D026751905747D0A4"), STRUCT_OFFSET(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized, PrimaryBoneAxis_32_A8D183D54C3B1A8D026751905747D0A4), TEXT("FVector") },
		};

		return URigVMNativized::ValidateUserDefinedStructLayout(
			TEXT("/ControlRig/Modules/RootModuleSettings.RootModuleSettings"),
			TEXT("FUserDefinedStruct_785BB3BD42E7C6BA88F5D49D0D24F0A1"),
			sizeof(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized),
			alignof(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized),
			Fields);
	}
}
