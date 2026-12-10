// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineTargetPoseData.h"

namespace UE::AnimGenOffline
{
	TConstArrayView<EAnimGenOfflineEffector> GetEffectorValues()
	{
		static constexpr EAnimGenOfflineEffector Values[] =
		{
			EAnimGenOfflineEffector::LeftHand,
			EAnimGenOfflineEffector::RightHand,
			EAnimGenOfflineEffector::LeftFoot,
			EAnimGenOfflineEffector::RightFoot,
			EAnimGenOfflineEffector::Hips
		};
		return Values;
	}

	FName GetFullBodyTargetChannelId()
	{
		static const FName ChannelId("FullBody");
		return ChannelId;
	}

	FName GetEffectorTargetChannelId(EAnimGenOfflineEffector Effector)
	{
		const TCHAR* EffectorName = GetEffectorModelName(Effector);
		return EffectorName ? FName(EffectorName) : NAME_None;
	}

	const TCHAR* GetEffectorModelName(EAnimGenOfflineEffector Effector)
	{
		switch (Effector)
		{
		case EAnimGenOfflineEffector::LeftHand:
			return TEXT("LeftHand");
		case EAnimGenOfflineEffector::RightHand:
			return TEXT("RightHand");
		case EAnimGenOfflineEffector::LeftFoot:
			return TEXT("LeftFoot");
		case EAnimGenOfflineEffector::RightFoot:
			return TEXT("RightFoot");
		case EAnimGenOfflineEffector::Hips:
			return TEXT("Hips");
		default:
			return nullptr;
		}
	}
}
