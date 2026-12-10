// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "UObject/Object.h"
#include "Net/Core/Connection/NetEnums.h"
#include "Iris/ReplicationSystem/ReplicationSystemTypes.h"
#include "NetRefHandleGenerator.generated.h"

#define UE_API IRISCORE_API

namespace UE::Net
{
	struct FNetRefHandleGeneratorBindParams
	{
		/**
		 * If set, this delegate will override the delegate in FReplicationSystemParams::ObjectToNetRefHandleSerial.
		 */
		FObjectToNetRefHandleSerial* ObjectToNetRefHandleSerial = nullptr;

		/**
		 * If set, this delegate will override the delegate in FReplicationSystemParams::NetRefHandleSerialToObject.
		 */
		FNetRefHandleSerialToObject* NetRefHandleSerialToObject = nullptr;
	};
}

UCLASS(MinimalAPI, Abstract, Transient)
class UNetRefHandleGenerator : public UObject
{
	GENERATED_BODY()

public:
	virtual ~UNetRefHandleGenerator() = default;

	/** 
	 * This function is used to bind bespoke functions to the delegates in Params.
	 */
	virtual void Bind(UE::Net::FNetRefHandleGeneratorBindParams& Params) PURE_VIRTUAL(UNetRefHandleGenerator::Bind, );
};

/** 
 * Generate a FNetRefHandle serial using an object's corresponding FRemoteObjectId.
 *
 * This generator requires UE_WITH_REMOTE_OBJECT_HANDLE to be defined.
 */
UCLASS(MinimalAPI)
class URemoteObjectNetRefHandleGenerator : public UNetRefHandleGenerator
{
	GENERATED_BODY()

public:
	UE_API virtual void Bind(UE::Net::FNetRefHandleGeneratorBindParams& Params) override;
};

/** 
 * Generate a FNetRefHandle serial for use in a multi-server environment that isn't using UE_WITH_REMOTE_OBJECT_HANDLE.
 *
 * The FNetRefHandle serial will reserve bits for a server id, and the remaining bits of the serial
 * will be used for an auto-incrementing serial number.
 */ 
UCLASS(MinimalAPI, Config=Engine, DefaultConfig)
class UMultiServerNetRefHandleGenerator : public UNetRefHandleGenerator
{
	GENERATED_BODY()

public:
	UE_API virtual void Bind(UE::Net::FNetRefHandleGeneratorBindParams& Params) override;

private:
	uint64 NextSerial = 1;

	UPROPERTY(Config)
	uint64 NumServerIdBits = 4;

	UPROPERTY(Config)
	uint32 ServerId = 0;

	UPROPERTY(Config)
	uint32 InitialSerial = 1;
};

#undef UE_API
