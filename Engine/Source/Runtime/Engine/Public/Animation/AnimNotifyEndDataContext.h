// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "AnimNodeMessages.h"

namespace UE::Anim {
	
// Notify Context Data containing if the notify state reached the end or was cancelled
// This is useful i.e When there's simultaneous instances of the same montage, to trigger start/end events of its notify states.
class FAnimNotifyEndDataContext : public UE::Anim::IAnimNotifyEventContextDataInterface
{
	DECLARE_NOTIFY_CONTEXT_INTERFACE(FAnimNotifyEndDataContext)

public:
	ENGINE_API explicit FAnimNotifyEndDataContext(bool bInReachedEnd);

	const bool bReachedEnd = false;
};

}	// namespace UE::Anim
