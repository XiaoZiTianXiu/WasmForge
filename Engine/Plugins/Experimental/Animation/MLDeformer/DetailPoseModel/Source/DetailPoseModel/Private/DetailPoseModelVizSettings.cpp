// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "DetailPoseModelVizSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DetailPoseModelVizSettings)

#if WITH_EDITORONLY_DATA
	FName UDetailPoseModelVizSettings::GetDetailPoseWeightPropertyName()
	{
		return GET_MEMBER_NAME_CHECKED(UDetailPoseModelVizSettings, DetailPoseWeight);
	}

	FName UDetailPoseModelVizSettings::GetDrawDetailPosePropertyName()
	{
		return GET_MEMBER_NAME_CHECKED(UDetailPoseModelVizSettings, bDrawDetailPose);
	}
#endif
