// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Core/CameraVariableReferences.h"

#include "Core/CameraVariableTable.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(CameraVariableReferences)

#define UE_CAMERA_VARIABLE_FOR_TYPE(ValueType, ValueName)\
const ValueType* F##ValueName##CameraVariableReference::GetValue(const UE::Cameras::FCameraVariableTable& VariableTable) const\
{\
	if (VariableID)\
	{\
		if (const ValueType* ActualValue = VariableTable.FindValue<ValueType>(VariableID))\
		{\
			return ActualValue;\
		}\
	}\
	return nullptr;\
}
UE_CAMERA_VARIABLE_FOR_ALL_TYPES()
#undef UE_CAMERA_VARIABLE_FOR_TYPE

