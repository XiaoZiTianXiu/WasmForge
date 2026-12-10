// Copyright Epic Games, Inc. All Rights Reserved.

// THIS FILE HAS BEEN AUTO-GENERATED. PLEASE DO NOT MANUALLY EDIT THIS FILE FURTHER.


#pragma once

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
#include "EControlRig_E_SkeletonData_9f63a266_Nativized.h"
#include "ControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized.h"

#include "Map_Skeleton_Tree_10d69f26_6d3dcebb_NativizedFn.generated.h"

#define UE_API CONTROLRIG_API

// Literal values for Map_Skeleton_Tree_10d69f26_6d3dcebb. Initialized lazily on first execute.
namespace Map_Skeleton_Tree_10d69f26_6d3dcebb_Literals
{
	static FRigUnit_HierarchyAddControlTransform_Settings RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Secondary_Settings;
	static FTransform Debug_Item_DebugTransformMutableItemSpace_WorldOffset = FTransform::Identity;
	static FVector Detect_Scale_Not_Equals_B = FVector::ZeroVector;
	static FVector RigVMModel_Construction_Event_Graph___Create_Sockets_Get_BBox_of_Skeleton_Offset = FVector::ZeroVector;
	static FVector Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_2_Value = FVector::ZeroVector;
	static FVector Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_3_Value = FVector::ZeroVector;
	static FVector Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_3_Value = FVector::ZeroVector;
	static FVector Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_2_Value = FVector::ZeroVector;
	static FVector Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_Value = FVector::ZeroVector;
	static FVector Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_3_Value = FVector::ZeroVector;
	static FVector Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_Value = FVector::ZeroVector;
	static FVector Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_Value = FVector::ZeroVector;
	static FVector Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_1_Value = FVector::ZeroVector;
	static FVector Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_Value = FVector::ZeroVector;
	static FVector Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_2_Value = FVector::ZeroVector;
	static FString Generate_Biped_Skeleton_Data_From_String_1_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_2_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_4_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_4_1_1_3_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_2_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_1_3_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_4_1_String;
	static TArray<double> LocalVariableDefault__Map_Skeleton_Tree_Lengths;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_String;
	static FLinearColor Debug_Item_DebugTransformMutableItemSpace_Color = FLinearColor(ForceInitToZero);
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_3_String;
	static FString Map_Skeleton_Tree_Print_Value;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_1_String;
	static FString Map_Skeleton_Tree_Print_Prefix;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_1_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_3_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_String;
	static FString Generate_Biped_Skeleton_Data_From_String_2_1_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_4_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_2_1_2_String;
	static FLinearColor RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Color = FLinearColor(ForceInitToZero);
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_String;
	static TArray<FName> RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Ignore;
	static FRigElementKey Map_Skeleton_Tree_ResolveConnector_Connector;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_2_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_3_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_3_String;
	static FString RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Description;
	static FLinearColor Map_Skeleton_Tree_Print_ScreenColor = FLinearColor(ForceInitToZero);
	static FString Generate_Biped_Skeleton_Data_From_String_1_1_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_3_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_2_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_1_1_2_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_4_String;
	static FString Generate_Biped_Skeleton_Data_From_String_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_4_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_2_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_5_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_2_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_1_String;
	static FString RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_3_Description;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_2_1_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_2_String;
	static TArray<FRigElementKey> Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Value;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_2_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_4_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_4_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_3_1_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_1_3_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_2_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_3_String;
	static TArray<FRigElementKey> LocalVariableDefault__Map_Skeleton_Tree_Bone_Tree;
	static FRigElementKey LocalVariableDefault__Map_Skeleton_Tree_Current_Pelvis;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_2_2_String;
	static FRigElementKey RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Parent;
	static TArray<FName> RigVMModel_Construction_Event_Graph___Create_Sockets_Find_first_in_Hierarchy_1_Search_for;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_4_1_1_String;
	static FRigElementKey Control_Stack_at_Position_SpawnControl_Parent;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_1_String;
	static FString RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_1_Description;
	static FString Generate_Biped_Skeleton_Data_From_String_2_1_String;
	static FRigElementKey LocalVariableDefault__Control_Stack_at_Position_the_null;
	static FString Generate_Biped_Skeleton_Data_From_String_5_String;
	static FRigElementKey LocalVariableDefault__Control_Stack_at_Position_the_control;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_1_1_1_2_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_2_1_1_2_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_4_String;
	static FString Detect_Scale_Print_Value;
	static FString Generate_Biped_Skeleton_Data_From_String_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_2_1_2_String;
	static FString Generate_Biped_Skeleton_Data_From_String_3_1_3_1_1_1_1_2_String;
	static FRigElementKey Detect_Scale_ResolveConnector_Connector;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_2_1_2_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_1_1_2_Values_0 = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_2_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_4_1_2_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_2_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_5_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_1_Values_0 = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_1_Values_1 = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_1_1_Values_0 = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_2_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_2_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_1_1_Values_1 = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_1_1_1_Values_0 = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_4_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_1_1_1_Values_1 = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_4_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_1_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_2_1_3_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_Values_0 = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_Values_1 = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_1_1_1_1_3_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_2_1_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_1_1_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_1_2_1_2_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_2_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_2_2_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Equals_2_1_B = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_2_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_2_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Equals_2_B = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_2_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_CollectionNameSearchArray_PartialName = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_Values_1 = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_Values_0 = NAME_None;
	static FName Map_Skeleton_Tree_Set_Metadata_5_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_1_1_1_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_2_Values_0 = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_2_Values_1 = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_1_1_1_1_Values_0 = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Create_Sockets_HierarchyAddSocket_1_3_Name = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_3_Name = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Create_Sockets_Concat_1_2_B = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_Set_Module_Metadata_3_Name = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_1_2_Name = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Create_Sockets_Create_Socket_at_Metadata_2_Name = NAME_None;
	static FName Map_Skeleton_Tree_Set_Metadata_2_Name = NAME_None;
	static FName Map_Skeleton_Tree_Set_Metadata_1_Name = NAME_None;
	static FName Add_Null_Above_Replace_New = NAME_None;
	static FName Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_2_Name = NAME_None;
	static FName Control_Stack_at_Position_Concat_1_1_B = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_Name = NAME_None;
	static FName Map_Skeleton_Tree_Set_Metadata_3_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_Values_0 = NAME_None;
	static FName Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_Name = NAME_None;
	static FName Control_Stack_at_Position_DISPATCH_RigDispatch_SetMetadata_1_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_Values_0 = NAME_None;
	static FName Control_Stack_at_Position_SetMetadataTag_Tag = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Make_Array_1_1_1_1_1_1_Values_1 = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_5_Name = NAME_None;
	static FName Map_Skeleton_Tree_Set_Metadata_4_Name = NAME_None;
	static FName Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_1_1_1_1_2_1_2_1_2_1_1_3_Name = NAME_None;
	static FName Control_Stack_at_Position_Concat_2_B = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Control_Suffix = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_1_2_Name = NAME_None;
	static FName INV_Root_DISPATCH_RigDispatch_GetMetadata_Name = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Create_Controls_Control_Stack_at_Position_2_Null_Suffix = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_5_Name = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_7_Name = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_3_4_Name = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_1_2_Name = NAME_None;
	static FName RigVMModel_Construction_Event_Graph___Generate_Metadata_for_Rig_DISPATCH_RigDispatch_SetModuleMetadata_4_4_Name = NAME_None;
	static FName Map_Skeleton_Tree_Set_Metadata_Name = NAME_None;
	static double Map_Skeleton_Tree_IsNearlyZero_Tolerance = 0.0;
	static double LocalVariableDefault__Map_Skeleton_Tree_Current_Dist = 0.0;
	static FRigVMDebugDrawSettings Debug_Item_DebugTransformMutableItemSpace_DebugDrawSettings;
	static float Detect_Scale_Print_ScreenDuration = 0.f;
	static float Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_Value = 0.f;
	static int32 Generate_Biped_Skeleton_Data_At_Index = 0;
	static float Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_2_Value = 0.f;
	static int32 LocalVariableDefault__Map_Skeleton_Tree_Depth = 0;
	static int32 Generate_Biped_Skeleton_Data_At_1_Index = 0;
	static float Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_3_Value = 0.f;
	static float Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_4_Value = 0.f;
	static int32 Generate_Biped_Skeleton_Data_At_3_1_Index = 0;
	static float Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_1_Value = 0.f;
	static float Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_6_1_2_Value = 0.f;
	static int32 Generate_Biped_Skeleton_Data_Equals_B = 0;
	static float LocalVariableDefault__ColorizeControls_position = 0.f;
	static float LocalVariable__FunctionLibrary___ColorizeControls_VariableNode_1_Value = 0.f;
	static float ColorizeControls_MathFloatGreater_B = 0.f;
	static float ColorizeControls_MathFloatIsNearlyZero_Tolerance = 0.f;
	static int32 Generate_Biped_Skeleton_Data_Equals_1_B = 0;
	static float Map_Skeleton_Tree_Print_ScreenDuration = 0.f;
	static float Parent_Set_Transform_Weight = 0.f;
	static float Generate_Biped_Skeleton_Data_Set_Module_Metadata_2_3_3_1_1_Value = 0.f;
	static ERigVMTransformSpace Control_Stack_at_Position_SpawnControl_OffsetSpace = (ERigVMTransformSpace)0;
	static EControlRig_E_SkeletonData_9f63a266_Nativized Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_1_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)0;
	static bool LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_Value = true;
	static bool LocalVariableDefault__Generate_Biped_Skeleton_Data_SkeletonFound = true;
	static bool Parent_ProjectTransformToNewParent_bChildInitial = true;
	static ERigUnitDebugTransformMode Debug_Item_DebugTransformMutableItemSpace_Mode = (ERigUnitDebugTransformMode)0;
	static EControlRig_E_SkeletonData_9f63a266_Nativized Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)0;
	static EControlRig_E_SkeletonData_9f63a266_Nativized Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_1_1_1_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)0;
	static ERigVMTransformSpace Parent_Set_Transform_Space = (ERigVMTransformSpace)0;
	static EControlRig_E_SkeletonData_9f63a266_Nativized Generate_Biped_Skeleton_Data_VariableNode_1_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)0;
	static EControlRig_E_SkeletonData_9f63a266_Nativized Generate_Biped_Skeleton_Data_VariableNode_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)0;
	static EControlRig_E_SkeletonData_9f63a266_Nativized Generate_Biped_Skeleton_Data_VariableNode_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)0;
	static EControlRig_E_SkeletonData_9f63a266_Nativized Generate_Biped_Skeleton_Data_VariableNode_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)0;
	static EControlRig_E_SkeletonData_9f63a266_Nativized Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_1_1_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)0;
	static ERigMetaDataNameSpace Generate_Biped_Skeleton_Data_Set_Module_Metadata_3_1_NameSpace = (ERigMetaDataNameSpace)0;
	static ERigMetaDataNameSpace Generate_Biped_Skeleton_Data_Set_Module_Metadata_6_NameSpace = (ERigMetaDataNameSpace)0;
	static ERigElementType Generate_Biped_Skeleton_Data_CollectionChildrenArray_2_TypeToSearch = (ERigElementType)0;
	static EControlRig_E_SkeletonData_9f63a266_Nativized Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)0;
	static bool LocalVariable__FunctionLibrary___Generate_Biped_Skeleton_Data_VariableNode_17_1_Value = true;
	static EControlRig_E_SkeletonData_9f63a266_Nativized Generate_Biped_Skeleton_Data_VariableNode_1_1_1_1_1_1_Value = (EControlRig_E_SkeletonData_9f63a266_Nativized)0;
	static ERigElementType Generate_Biped_Skeleton_Data_CollectionNameSearchArray_TypeToSearch = (ERigElementType)0;
	static bool Parent_Set_Transform_bInitial = true;
	static bool bLiteralsInitialized = false;
	void InitializeLiterals();
} // namespace Map_Skeleton_Tree_10d69f26_6d3dcebb_Literals

// Work memory for Map_Skeleton_Tree_10d69f26_6d3dcebb.
USTRUCT()
struct FRigUnit_Map_Skeleton_Tree_10d69f26_6d3dcebb_Work : public FRigVMNativizedMemoryStruct
{
	GENERATED_BODY()

	FRigUnit_Map_Skeleton_Tree_10d69f26_6d3dcebb_Work() = default;


	FTransform Map_Skeleton_Tree_GetTransform_1_Transform = FTransform::Identity;
	FTransform Map_Skeleton_Tree_GetTransform_2_Transform = FTransform::Identity;
	FTransform Map_Skeleton_Tree_For_Each_1_Element = FTransform::Identity;
	FTransform Map_Skeleton_Tree_GetTransform_Transform = FTransform::Identity;
	FBox Map_Skeleton_Tree_RigVMFunction_MathBoxFromArray_Box;
	FVector Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_B = FVector::ZeroVector;
	FVector Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_A = FVector::ZeroVector;
	FVector Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_2_A__IO = FVector::ZeroVector;
	FVector Map_Skeleton_Tree_RigVMFunction_MathBoxFromArray_Center = FVector::ZeroVector;
	FVector Map_Skeleton_Tree_RigVMFunction_MathBoxFromArray_Size = FVector::ZeroVector;
	FVector Map_Skeleton_Tree_RigVMFunction_MathBoxFromArray_Maximum = FVector::ZeroVector;
	FVector Map_Skeleton_Tree_RigVMFunction_MathBoxFromArray_Minimum = FVector::ZeroVector;
	FVector Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_1_B__IO = FVector::ZeroVector;
	FVector Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_1_A__IO = FVector::ZeroVector;
	FVector Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_2_B__IO = FVector::ZeroVector;
	TArray<FRigElementKey> LocalVariable__Map_Skeleton_Tree_Bone_Tree;
	TArray<double> LocalVariable__Map_Skeleton_Tree_Lengths;
	TArray<FVector> Map_Skeleton_Tree_RigVMFunction_MathTransformArrayToSRT_Scales;
	TArray<FQuat> Map_Skeleton_Tree_RigVMFunction_MathTransformArrayToSRT_Rotations;
	TArray<FVector> Map_Skeleton_Tree_RigVMFunction_MathTransformArrayToSRT_Translations;
	TArray<TArray<FCachedRigElement>> Map_Skeleton_Tree_GetTransformItemArray_1_CachedIndex;
	TArray<FTransform> Map_Skeleton_Tree_GetTransformItemArray_1_Transforms;
	TArray<FCachedRigElement> Map_Skeleton_Tree_GetTransform_2_CachedIndex;
	FRigElementKey Map_Skeleton_Tree_For_Each_2_Element;
	TArray<FCachedRigElement> Map_Skeleton_Tree_Set_Metadata_5_Cache;
	TArray<FCachedRigElement> Map_Skeleton_Tree_Set_Metadata_4_Cache;
	TArray<FCachedRigElement> Map_Skeleton_Tree_Set_Metadata_3_Cache;
	TArray<float> Map_Skeleton_Tree_Set_Metadata_3_Value;
	TArray<FCachedRigElement> Map_Skeleton_Tree_GetTransform_1_CachedIndex;
	TArray<TArray<FCachedRigElement>> Map_Skeleton_Tree_GetTransformItemArray_CachedIndex;
	TArray<FTransform> Map_Skeleton_Tree_GetTransformItemArray_Transforms;
	TArray<FRigElementKey> Map_Skeleton_Tree_CollectionChildrenArray_2_Items;
	TArray<FCachedRigElement> Map_Skeleton_Tree_Set_Metadata_2_Cache;
	TArray<FCachedRigElement> Map_Skeleton_Tree_GetTransform_CachedIndex;
	TArray<FCachedRigElement> Map_Skeleton_Tree_Set_Metadata_1_Cache;
	TArray<FRigElementKey> Map_Skeleton_Tree_CollectionChildrenArray_1_Items;
	TArray<FCachedRigElement> Map_Skeleton_Tree_Set_Metadata_Cache;
	TArray<FCachedRigElement> Map_Skeleton_Tree_HierarchyGetParent_CachedParent;
	TArray<FCachedRigElement> Map_Skeleton_Tree_HierarchyGetParent_CachedChild;
	FRigElementKey Map_Skeleton_Tree_HierarchyGetParent_Parent;
	FRigElementKey Map_Skeleton_Tree_For_Each_Element;
	TArray<FRigElementKey> Map_Skeleton_Tree_CollectionChildrenArray_Items;
	FRigElementKey Map_Skeleton_Tree_ResolveConnector_Result;
	FName Map_Skeleton_Tree_For_Each_1_BlockToRun = NAME_None;
	FName Map_Skeleton_Tree_RigVMFunction_ControlFlowBranch_1_BlockToRun = NAME_None;
	FName Map_Skeleton_Tree_For_Each_2_BlockToRun = NAME_None;
	FName Map_Skeleton_Tree_For_Each_BlockToRun = NAME_None;
	double Map_Skeleton_Tree_Greater_1_B = 0.0;
	double Map_Skeleton_Tree_Greater_B = 0.0;
	double Map_Skeleton_Tree_Greater_A = 0.0;
	double Map_Skeleton_Tree_LessEqual_B = 0.0;
	double Map_Skeleton_Tree_GreaterEqual_1_A = 0.0;
	double Map_Skeleton_Tree_ArraySum_Sum = 0.0;
	double Map_Skeleton_Tree_Add_Element = 0.0;
	double LocalVariable__Map_Skeleton_Tree_Current_Dist = 0.0;
	int32 Map_Skeleton_Tree_For_Each_2_Count = 0;
	int32 Map_Skeleton_Tree_For_Each_Index = 0;
	int32 LocalVariable__Map_Skeleton_Tree_Depth = 0;
	int32 Map_Skeleton_Tree_For_Each_1_Index = 0;
	float Map_Skeleton_Tree_For_Each_Ratio = 0.f;
	int32 Map_Skeleton_Tree_For_Each_2_Index = 0;
	int32 Map_Skeleton_Tree_For_Each_Count = 0;
	float Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_1_Result = 0.f;
	int32 Map_Skeleton_Tree_Add_1_Result = 0;
	int32 Map_Skeleton_Tree_Add_Index = 0;
	float Map_Skeleton_Tree_For_Each_2_Ratio = 0.f;
	float Map_Skeleton_Tree_For_Each_1_Ratio = 0.f;
	float Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_Result = 0.f;
	float Map_Skeleton_Tree_RigVMFunction_MathVectorDistance_2_Result = 0.f;
	int32 Map_Skeleton_Tree_For_Each_1_Count = 0;
	bool Map_Skeleton_Tree_LessEqual_Result = true;
	bool Map_Skeleton_Tree_RigVMFunction_MathBoolAnd_Result = true;
	bool Map_Skeleton_Tree_Greater_Result = true;
	bool Map_Skeleton_Tree_Greater_1_Result = true;
	bool Map_Skeleton_Tree_RigVMFunction_MathBoolAnd_1_Result = true;
	bool Map_Skeleton_Tree_Set_Metadata_Success = true;
	bool Map_Skeleton_Tree_ResolveConnector_bIsConnected = true;
	bool Map_Skeleton_Tree_Set_Metadata_3_Success = true;
	bool Map_Skeleton_Tree_Set_Metadata_4_Success = true;
	bool Map_Skeleton_Tree_Set_Metadata_1_Success = true;
	bool Map_Skeleton_Tree_IsNearlyZero_Result = true;
	bool Map_Skeleton_Tree_Set_Metadata_5_Success = true;
	bool Map_Skeleton_Tree_Set_Metadata_2_Success = true;
	bool Map_Skeleton_Tree_GreaterEqual_1_Result = true;

	// Call frame for nativized execution; not a UPROPERTY.
	FRigVMExecuteCallFrame Frame;

	// Lazy init flag; not a UPROPERTY.
	bool bInitialized = false;

	// Initializes work memory defaults. Safe to call multiple times (lazy).
	UE_API void Initialize();

	UE_API virtual void GetUserDefinedDependencies(TArray<const UObject*>& OutDependencies) const override;
};

// Lazy properties for Map_Skeleton_Tree_10d69f26_6d3dcebb.
USTRUCT()
struct FRigUnit_Map_Skeleton_Tree_10d69f26_6d3dcebb_LazyProperties
{
	GENERATED_BODY()

	FRigUnit_Map_Skeleton_Tree_10d69f26_6d3dcebb_LazyProperties() = default;

	UPROPERTY()
	FRigElementKey True_1070_1;
	UPROPERTY()
	FRigElementKey False_1070_2;
	UPROPERTY()
	FVector True_1181_1 = FVector::ZeroVector;
	UPROPERTY()
	FVector False_1181_2 = FVector::ZeroVector;
	UPROPERTY()
	float True_1354_1 = 0.f;
	UPROPERTY()
	float False_1354_2 = 0.f;
};

// Dispatch properties for Map_Skeleton_Tree_10d69f26_6d3dcebb.
USTRUCT()
struct FRigUnit_Map_Skeleton_Tree_10d69f26_6d3dcebb_DispatchProperties
{
	GENERATED_BODY()

	FRigUnit_Map_Skeleton_Tree_10d69f26_6d3dcebb_DispatchProperties() = default;

	UPROPERTY()
	TArray<FName> Invoke_RigVMDispatch_ArrayMake_000_Values;
	UPROPERTY()
	TArray<FName> Invoke_RigVMDispatch_ArrayMake_000_Array;
	UPROPERTY()
	TArray<FName> Invoke_RigVMDispatch_ArrayGetAtIndex_001_Array;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayGetAtIndex_001_Index = 0;
	UPROPERTY()
	FName Invoke_RigVMDispatch_ArrayGetAtIndex_001_Element = NAME_None;
	UPROPERTY()
	FString Invoke_RigDispatch_FromString_003_String;
	UPROPERTY()
	FName Invoke_RigDispatch_FromString_003_Result = NAME_None;
	UPROPERTY()
	FName Invoke_RigDispatch_SetModuleMetadata_004_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetModuleMetadata_004_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_SetModuleMetadata_004_Value;
	UPROPERTY()
	bool Invoke_RigDispatch_SetModuleMetadata_004_Success = true;
	UPROPERTY()
	FName Invoke_RigDispatch_SetModuleMetadata_005_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetModuleMetadata_005_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	float Invoke_RigDispatch_SetModuleMetadata_005_Value = 0.f;
	UPROPERTY()
	bool Invoke_RigDispatch_SetModuleMetadata_005_Success = true;
	UPROPERTY()
	FName Invoke_RigDispatch_SetModuleMetadata_006_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetModuleMetadata_006_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	FVector Invoke_RigDispatch_SetModuleMetadata_006_Value = FVector::ZeroVector;
	UPROPERTY()
	bool Invoke_RigDispatch_SetModuleMetadata_006_Success = true;
	UPROPERTY()
	FName Invoke_RigDispatch_SetModuleMetadata_007_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetModuleMetadata_007_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigDispatch_SetModuleMetadata_007_Value;
	UPROPERTY()
	bool Invoke_RigDispatch_SetModuleMetadata_007_Success = true;
	UPROPERTY()
	FName Invoke_RigDispatch_SetModuleMetadata_008_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetModuleMetadata_008_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	bool Invoke_RigDispatch_SetModuleMetadata_008_Value = true;
	UPROPERTY()
	bool Invoke_RigDispatch_SetModuleMetadata_008_Success = true;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayGetNum_011_Array;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayGetNum_011_Num = 0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_CoreEquals_012_A = 0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_CoreEquals_012_B = 0;
	UPROPERTY()
	bool Invoke_RigVMDispatch_CoreEquals_012_Result = true;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayGetAtIndex_002_Array;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayGetAtIndex_002_Index = 0;
	UPROPERTY()
	FRigElementKey Invoke_RigVMDispatch_ArrayGetAtIndex_002_Element;
	UPROPERTY()
	FName Invoke_RigVMDispatch_CoreEquals_013_A = NAME_None;
	UPROPERTY()
	FName Invoke_RigVMDispatch_CoreEquals_013_B = NAME_None;
	UPROPERTY()
	bool Invoke_RigVMDispatch_CoreEquals_013_Result = true;
	UPROPERTY()
	TArray<bool> Invoke_RigVMDispatch_ArrayClone_015_Array;
	UPROPERTY()
	TArray<bool> Invoke_RigVMDispatch_ArrayClone_015_Clone;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayIterator_016_Array;
	UPROPERTY()
	FRigElementKey Invoke_RigVMDispatch_ArrayIterator_016_Element;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_016_Index = 0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_016_Count = 0;
	UPROPERTY()
	float Invoke_RigVMDispatch_ArrayIterator_016_Ratio = 0.f;
	UPROPERTY()
	FName Invoke_RigVMDispatch_ArrayIterator_016_BlockToRun = NAME_None;
	UPROPERTY()
	TArray<double> Invoke_RigVMDispatch_ArrayReset_019_Array;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_SetMetadata_020_Item;
	UPROPERTY()
	FName Invoke_RigDispatch_SetMetadata_020_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetMetadata_020_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	TArray<FCachedRigElement> Invoke_RigDispatch_SetMetadata_020_Cache;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_SetMetadata_020_Value;
	UPROPERTY()
	bool Invoke_RigDispatch_SetMetadata_020_Success = true;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_SetMetadata_021_Item;
	UPROPERTY()
	FName Invoke_RigDispatch_SetMetadata_021_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetMetadata_021_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	TArray<FCachedRigElement> Invoke_RigDispatch_SetMetadata_021_Cache;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigDispatch_SetMetadata_021_Value;
	UPROPERTY()
	bool Invoke_RigDispatch_SetMetadata_021_Success = true;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_SetMetadata_022_Item;
	UPROPERTY()
	FName Invoke_RigDispatch_SetMetadata_022_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetMetadata_022_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	TArray<FCachedRigElement> Invoke_RigDispatch_SetMetadata_022_Cache;
	UPROPERTY()
	FTransform Invoke_RigDispatch_SetMetadata_022_Value = FTransform::Identity;
	UPROPERTY()
	bool Invoke_RigDispatch_SetMetadata_022_Success = true;
	UPROPERTY()
	TArray<FTransform> Invoke_RigVMDispatch_ArrayIterator_017_Array;
	UPROPERTY()
	FTransform Invoke_RigVMDispatch_ArrayIterator_017_Element = FTransform::Identity;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_017_Index = 0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_017_Count = 0;
	UPROPERTY()
	float Invoke_RigVMDispatch_ArrayIterator_017_Ratio = 0.f;
	UPROPERTY()
	FName Invoke_RigVMDispatch_ArrayIterator_017_BlockToRun = NAME_None;
	UPROPERTY()
	TArray<double> Invoke_RigVMDispatch_ArrayAdd_026_Array;
	UPROPERTY()
	double Invoke_RigVMDispatch_ArrayAdd_026_Element = 0.0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayAdd_026_Index = 0;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_SetMetadata_023_Item;
	UPROPERTY()
	FName Invoke_RigDispatch_SetMetadata_023_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetMetadata_023_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	TArray<FCachedRigElement> Invoke_RigDispatch_SetMetadata_023_Cache;
	UPROPERTY()
	TArray<float> Invoke_RigDispatch_SetMetadata_023_Value;
	UPROPERTY()
	bool Invoke_RigDispatch_SetMetadata_023_Success = true;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_SetMetadata_024_Item;
	UPROPERTY()
	FName Invoke_RigDispatch_SetMetadata_024_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetMetadata_024_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	TArray<FCachedRigElement> Invoke_RigDispatch_SetMetadata_024_Cache;
	UPROPERTY()
	int32 Invoke_RigDispatch_SetMetadata_024_Value = 0;
	UPROPERTY()
	bool Invoke_RigDispatch_SetMetadata_024_Success = true;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_SetMetadata_025_Item;
	UPROPERTY()
	FName Invoke_RigDispatch_SetMetadata_025_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetMetadata_025_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	TArray<FCachedRigElement> Invoke_RigDispatch_SetMetadata_025_Cache;
	UPROPERTY()
	bool Invoke_RigDispatch_SetMetadata_025_Value = true;
	UPROPERTY()
	bool Invoke_RigDispatch_SetMetadata_025_Success = true;
	UPROPERTY()
	FString Invoke_RigVMDispatch_Print_027_Prefix;
	UPROPERTY()
	FString Invoke_RigVMDispatch_Print_027_Value;
	UPROPERTY()
	bool Invoke_RigVMDispatch_Print_027_Enabled = true;
	UPROPERTY()
	float Invoke_RigVMDispatch_Print_027_ScreenDuration = 0.f;
	UPROPERTY()
	FLinearColor Invoke_RigVMDispatch_Print_027_ScreenColor = FLinearColor(ForceInitToZero);
	UPROPERTY()
	FVector Invoke_RigVMDispatch_CoreNotEquals_028_A = FVector::ZeroVector;
	UPROPERTY()
	FVector Invoke_RigVMDispatch_CoreNotEquals_028_B = FVector::ZeroVector;
	UPROPERTY()
	bool Invoke_RigVMDispatch_CoreNotEquals_028_Result = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_029_Condition = true;
	UPROPERTY()
	FRigElementKey Invoke_RigVMDispatch_If_029_True;
	UPROPERTY()
	FRigElementKey Invoke_RigVMDispatch_If_029_False;
	UPROPERTY()
	FRigElementKey Invoke_RigVMDispatch_If_029_Result;
	UPROPERTY()
	TArray<FName> Invoke_RigVMDispatch_ArrayIterator_018_Array;
	UPROPERTY()
	FName Invoke_RigVMDispatch_ArrayIterator_018_Element = NAME_None;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_018_Index = 0;
	UPROPERTY()
	int32 Invoke_RigVMDispatch_ArrayIterator_018_Count = 0;
	UPROPERTY()
	float Invoke_RigVMDispatch_ArrayIterator_018_Ratio = 0.f;
	UPROPERTY()
	FName Invoke_RigVMDispatch_ArrayIterator_018_BlockToRun = NAME_None;
	UPROPERTY()
	FName Invoke_RigDispatch_GetModuleMetadata_033_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_GetModuleMetadata_033_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_GetModuleMetadata_033_Default;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_GetModuleMetadata_033_Value;
	UPROPERTY()
	bool Invoke_RigDispatch_GetModuleMetadata_033_Found = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_030_Condition = true;
	UPROPERTY()
	FVector Invoke_RigVMDispatch_If_030_True = FVector::ZeroVector;
	UPROPERTY()
	FVector Invoke_RigVMDispatch_If_030_False = FVector::ZeroVector;
	UPROPERTY()
	FVector Invoke_RigVMDispatch_If_030_Result = FVector::ZeroVector;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayDifference_035_Array;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayDifference_035_Other;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayDifference_035_Result;
	UPROPERTY()
	float Invoke_RigVMDispatch_CoreEquals_014_A = 0.f;
	UPROPERTY()
	float Invoke_RigVMDispatch_CoreEquals_014_B = 0.f;
	UPROPERTY()
	bool Invoke_RigVMDispatch_CoreEquals_014_Result = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_031_Condition = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_031_True = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_031_False = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_031_Result = true;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_GetMetadata_036_Item;
	UPROPERTY()
	FName Invoke_RigDispatch_GetMetadata_036_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_GetMetadata_036_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	TArray<FCachedRigElement> Invoke_RigDispatch_GetMetadata_036_Cache;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_GetMetadata_036_Default;
	UPROPERTY()
	FRigElementKey Invoke_RigDispatch_GetMetadata_036_Value;
	UPROPERTY()
	bool Invoke_RigDispatch_GetMetadata_036_Found = true;
	UPROPERTY()
	FName Invoke_RigDispatch_SetModuleMetadata_009_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetModuleMetadata_009_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	FLinearColor Invoke_RigDispatch_SetModuleMetadata_009_Value = FLinearColor(ForceInitToZero);
	UPROPERTY()
	bool Invoke_RigDispatch_SetModuleMetadata_009_Success = true;
	UPROPERTY()
	bool Invoke_RigVMDispatch_If_032_Condition = true;
	UPROPERTY()
	float Invoke_RigVMDispatch_If_032_True = 0.f;
	UPROPERTY()
	float Invoke_RigVMDispatch_If_032_False = 0.f;
	UPROPERTY()
	float Invoke_RigVMDispatch_If_032_Result = 0.f;
	UPROPERTY()
	FName Invoke_RigDispatch_SetModuleMetadata_010_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_SetModuleMetadata_010_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	FName Invoke_RigDispatch_SetModuleMetadata_010_Value = NAME_None;
	UPROPERTY()
	bool Invoke_RigDispatch_SetModuleMetadata_010_Success = true;
	UPROPERTY()
	FName Invoke_RigDispatch_GetModuleMetadata_034_Name = NAME_None;
	UPROPERTY()
	ERigMetaDataNameSpace Invoke_RigDispatch_GetModuleMetadata_034_NameSpace = (ERigMetaDataNameSpace)0;
	UPROPERTY()
	float Invoke_RigDispatch_GetModuleMetadata_034_Default = 0.f;
	UPROPERTY()
	float Invoke_RigDispatch_GetModuleMetadata_034_Value = 0.f;
	UPROPERTY()
	bool Invoke_RigDispatch_GetModuleMetadata_034_Found = true;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayClone_4533_Array;
	UPROPERTY()
	TArray<FRigElementKey> Invoke_RigVMDispatch_ArrayClone_4533_Clone;
};

// Nativized callable: /ControlRig/Modules/Modules58/Root.Root_C:Map Skeleton Tree
USTRUCT(meta=(NativizedCallableHash="326910471", DisplayName="Map_Skeleton_Tree (Nativized)"))
struct FRigUnit_Map_Skeleton_Tree_10d69f26_6d3dcebb : public FRigUnitMutable
{
	GENERATED_BODY()

	RIGVM_METHOD()
	UE_API virtual void Execute() override;

	UPROPERTY(meta=(Output))
	FRigElementKey Pelvis;
	UPROPERTY(meta=(Output))
	bool isBiped = true;

	UPROPERTY(meta=(Hidden))
	FRigUnit_Map_Skeleton_Tree_10d69f26_6d3dcebb_Work Work;

	UE_API static const FName& Resolve_PropertyPath_FRigElementKey_Name(const FRigElementKey& Value_0);
	UE_API static FName& Resolve_PropertyPath_FRigElementKey_Name(FRigElementKey& Value_0);
	UE_API static const FName& Resolve_PropertyPath_TArray_FRigElementKey__0_Name(const TArray<FRigElementKey>& Value_0);
	UE_API static FName& Resolve_PropertyPath_TArray_FRigElementKey__0_Name(TArray<FRigElementKey>& Value_0);
	UE_API static const FName& Resolve_PropertyPath_TArray_FRigElementKey__1_Name(const TArray<FRigElementKey>& Value_0);
	UE_API static FName& Resolve_PropertyPath_TArray_FRigElementKey__1_Name(TArray<FRigElementKey>& Value_0);
	UE_API static const FName& Resolve_PropertyPath_TArray_FRigElementKey__2_Name(const TArray<FRigElementKey>& Value_0);
	UE_API static FName& Resolve_PropertyPath_TArray_FRigElementKey__2_Name(TArray<FRigElementKey>& Value_0);
	UE_API static const FName& Resolve_PropertyPath_TArray_FRigElementKey__3_Name(const TArray<FRigElementKey>& Value_0);
	UE_API static FName& Resolve_PropertyPath_TArray_FRigElementKey__3_Name(TArray<FRigElementKey>& Value_0);
	UE_API static const FName& Resolve_PropertyPath_TArray_FRigElementKey__4_Name(const TArray<FRigElementKey>& Value_0);
	UE_API static FName& Resolve_PropertyPath_TArray_FRigElementKey__4_Name(TArray<FRigElementKey>& Value_0);
	UE_API static const FName& Resolve_PropertyPath_TArray_FRigElementKey__5_Name(const TArray<FRigElementKey>& Value_0);
	UE_API static FName& Resolve_PropertyPath_TArray_FRigElementKey__5_Name(TArray<FRigElementKey>& Value_0);
	UE_API static const FName& Resolve_PropertyPath_TArray_FRigElementKey__6_Name(const TArray<FRigElementKey>& Value_0);
	UE_API static FName& Resolve_PropertyPath_TArray_FRigElementKey__6_Name(TArray<FRigElementKey>& Value_0);
	UE_API static const FName& Resolve_PropertyPath_TArray_FRigElementKey__7_Name(const TArray<FRigElementKey>& Value_0);
	UE_API static FName& Resolve_PropertyPath_TArray_FRigElementKey__7_Name(TArray<FRigElementKey>& Value_0);
	UE_API static const FName& Resolve_PropertyPath_TArray_FRigElementKey__8_Name(const TArray<FRigElementKey>& Value_0);
	UE_API static FName& Resolve_PropertyPath_TArray_FRigElementKey__8_Name(TArray<FRigElementKey>& Value_0);
	UE_API static const FName& Resolve_PropertyPath_TArray_FRigElementKey__9_Name(const TArray<FRigElementKey>& Value_0);
	UE_API static FName& Resolve_PropertyPath_TArray_FRigElementKey__9_Name(TArray<FRigElementKey>& Value_0);
	UE_API static const FVector& Resolve_PropertyPath_FTransform_Translation(const FTransform& Value_0);
	UE_API static FVector& Resolve_PropertyPath_FTransform_Translation(FTransform& Value_0);
	UE_API static const double& Resolve_PropertyPath_FVector_Z(const FVector& Value_0);
	UE_API static double& Resolve_PropertyPath_FVector_Z(FVector& Value_0);
	UE_API static const double& Resolve_PropertyPath_FTransform_Translation_Z(const FTransform& Value_0);
	UE_API static double& Resolve_PropertyPath_FTransform_Translation_Z(FTransform& Value_0);
	UE_API static const double& Resolve_PropertyPath_FVector_X(const FVector& Value_0);
	UE_API static double& Resolve_PropertyPath_FVector_X(FVector& Value_0);
	UE_API static const double& Resolve_PropertyPath_FVector_Y(const FVector& Value_0);
	UE_API static double& Resolve_PropertyPath_FVector_Y(FVector& Value_0);
	UE_API static const FVector& Resolve_PropertyPath_FTransform_Scale3D(const FTransform& Value_0);
	UE_API static FVector& Resolve_PropertyPath_FTransform_Scale3D(FTransform& Value_0);
	UE_API static const double& Resolve_PropertyPath_FTransform_Translation_X(const FTransform& Value_0);
	UE_API static double& Resolve_PropertyPath_FTransform_Translation_X(FTransform& Value_0);
	UE_API static const double& Resolve_PropertyPath_FTransform_Translation_Y(const FTransform& Value_0);
	UE_API static double& Resolve_PropertyPath_FTransform_Translation_Y(FTransform& Value_0);
	UE_API static const FQuat& Resolve_PropertyPath_FTransform_Rotation(const FTransform& Value_0);
	UE_API static FQuat& Resolve_PropertyPath_FTransform_Rotation(FTransform& Value_0);
	UE_API static const double& Resolve_PropertyPath_FTransform_Scale3D_X(const FTransform& Value_0);
	UE_API static double& Resolve_PropertyPath_FTransform_Scale3D_X(FTransform& Value_0);
	UE_API static const double& Resolve_PropertyPath_FTransform_Scale3D_Y(const FTransform& Value_0);
	UE_API static double& Resolve_PropertyPath_FTransform_Scale3D_Y(FTransform& Value_0);
	UE_API static const double& Resolve_PropertyPath_FTransform_Scale3D_Z(const FTransform& Value_0);
	UE_API static double& Resolve_PropertyPath_FTransform_Scale3D_Z(FTransform& Value_0);
	UE_API static const FName& Resolve_PropertyPath_TArray_FName__0(const TArray<FName>& Value_0);
	UE_API static FName& Resolve_PropertyPath_TArray_FName__0(TArray<FName>& Value_0);
	UE_API static const FLinearColor& Resolve_PropertyPath_FRootModuleSettings_CenterColor_9_451815E74D067531F58F1481A1F1093A(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static FLinearColor& Resolve_PropertyPath_FRootModuleSettings_CenterColor_9_451815E74D067531F58F1481A1F1093A(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static const FLinearColor& Resolve_PropertyPath_FRootModuleSettings_LeftColor_3_60E0FC7C4964D6B4715715982DE2A283(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static FLinearColor& Resolve_PropertyPath_FRootModuleSettings_LeftColor_3_60E0FC7C4964D6B4715715982DE2A283(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static const FLinearColor& Resolve_PropertyPath_FRootModuleSettings_RightColor_5_67D706DE4B2A6BE69062AC809AB67FC7(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static FLinearColor& Resolve_PropertyPath_FRootModuleSettings_RightColor_5_67D706DE4B2A6BE69062AC809AB67FC7(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static const double& Resolve_PropertyPath_FRootModuleSettings_ControlSize_12_1266EFC440EAC0A0D120DC82EC6819EA(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static double& Resolve_PropertyPath_FRootModuleSettings_ControlSize_12_1266EFC440EAC0A0D120DC82EC6819EA(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static const FName& Resolve_PropertyPath_FRootModuleSettings_Prefix_20_9FB234E04294BF8728C826BB7A5A144F(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static FName& Resolve_PropertyPath_FRootModuleSettings_Prefix_20_9FB234E04294BF8728C826BB7A5A144F(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static const FName& Resolve_PropertyPath_FRootModuleSettings_ControlSuffix_38_22656303422ECA15BCBD2B9A8541606C(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static FName& Resolve_PropertyPath_FRootModuleSettings_ControlSuffix_38_22656303422ECA15BCBD2B9A8541606C(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static const FName& Resolve_PropertyPath_FRootModuleSettings_LeftSideSuffix_23_F8BB44E641ACB29C10E9F987EFD35CD4(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static FName& Resolve_PropertyPath_FRootModuleSettings_LeftSideSuffix_23_F8BB44E641ACB29C10E9F987EFD35CD4(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static const FName& Resolve_PropertyPath_FRootModuleSettings_RightSideSuffix_24_BE663DAD44EDF30D2B2A25A7CA2C2175(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static FName& Resolve_PropertyPath_FRootModuleSettings_RightSideSuffix_24_BE663DAD44EDF30D2B2A25A7CA2C2175(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static const FVector& Resolve_PropertyPath_FRootModuleSettings_LeftAxis_52_E98ECC694A393A4B61254D90307E93E4(const FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);
	UE_API static FVector& Resolve_PropertyPath_FRootModuleSettings_LeftAxis_52_E98ECC694A393A4B61254D90307E93E4(FControlRig_RootModuleSettings_785BB3BD42E7C6BA88F5D49D0D24F0A1_Nativized& Value_0);

	// Validity key: regenerate when any of these change.
	static constexpr uint32 FunctionHash = 1832767163u;
	static constexpr uint16 CodeGenVersion = 1;
	static constexpr int32 RigVMObjectVersion = 27;
};

#undef UE_API
