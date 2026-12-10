// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SkeletonDetails.h"

#include "Animation/Skeleton.h"
#include "DetailLayoutBuilder.h"
#include "Misc/AssertionMacros.h"

TSharedRef<IDetailCustomization> FSkeletonDetails::MakeInstance()
{
	return MakeShareable(new FSkeletonDetails());
}

void FSkeletonDetails::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	DetailBuilder.HideProperty(GET_MEMBER_NAME_CHECKED(USkeleton, BoneTree));
}

