// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "SubsonicEventSubscriberInterface.h"
#include "Subsystems/AudioEngineSubsystem.h"

#include "SubsonicEventSubscriberBase.generated.h"

#define UE_API SUBSONICENGINE_API


namespace UE::Subsonic
{
	// Forward Declarations
	class USubsonicSubsystem;

	UCLASS(MinimalAPI, Abstract)
		class USubsonicEventSubscriberBase : public UAudioEngineSubsystem, public Core::ISubsonicEventSubscriberInterface
	{
		GENERATED_BODY()

	public:
		void Initialize(FSubsystemCollectionBase& Collection);
		void Deinitialize();
	};
} // namespace UE::Subsonic
#undef UE_API // SUBSONICENGINE_API