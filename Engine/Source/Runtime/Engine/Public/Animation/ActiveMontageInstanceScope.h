// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNodeMessages.h"

namespace UE::Anim {
	
// Notify Context Data containing the Instance ID of the montage that triggered this notify
// This is useful i.e When there's simultaneous instances of the same montage, to trigger start/end events of its notify states.
class FAnimNotifyMontageInstanceContext : public UE::Anim::IAnimNotifyEventContextDataInterface
{
	DECLARE_NOTIFY_CONTEXT_INTERFACE_API(FAnimNotifyMontageInstanceContext, ENGINE_API)
public:
	ENGINE_API FAnimNotifyMontageInstanceContext(const int32 InMontageInstanceID);
	const int32 MontageInstanceID;
};

}	// namespace UE::Anim
