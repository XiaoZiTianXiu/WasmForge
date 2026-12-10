// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Interfaces/IRestorationListener.h"
#include "Templates/UnrealTemplate.h"

class UActorComponent;

namespace UE::LevelSnapshots::Private
{
	/**
	 * Convenience type that calls FLevelSnaphshotsModule::OnPreRemoveComponent and FLevelSnaphshotsModule::OnPostRemoveComponent.
	 */
	class FRemoveComponentScope : public FNoncopyable
	{
		FPostRemoveComponentParams Params;
	public:

		FRemoveComponentScope(UActorComponent* RemovedComponent);
		~FRemoveComponentScope();
	};
}


