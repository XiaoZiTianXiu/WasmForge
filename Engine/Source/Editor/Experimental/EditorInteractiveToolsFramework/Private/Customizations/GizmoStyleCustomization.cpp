// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "GizmoStyleCustomization.h"

#include "IDetailChildrenBuilder.h"
#include "IStructureDataProvider.h"

FName FTransformGizmoStyleCustomization::GetTargetPropertyName() const
{
	return GET_MEMBER_NAME_CHECKED(FGizmosParameters, Style);
}

FName FTransformGizmoStyleCustomization::GetTargetCategoryName() const
{
	static FLazyName CategoryName(TEXT("Style"));
	return CategoryName;
}

const UScriptStruct* FTransformGizmoStyleCustomization::GetTargetStructType() const
{
	static const UScriptStruct* StructType = FTransformGizmoStyle::StaticStruct();
	return StructType;
}

const void* FTransformGizmoStyleCustomization::GetDefaultValue() const
{
	return &DefaultStyle;
}
