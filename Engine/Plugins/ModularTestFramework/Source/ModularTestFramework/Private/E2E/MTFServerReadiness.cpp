// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "E2E/MTFServerReadiness.h"

#include "CoreGlobals.h"
#include "Misc/AssertionMacros.h"
#include "Templates/UnrealTemplate.h"

namespace UE::MTF::E2E
{
	namespace Private
	{
		TFunction<bool(const UWorld&)> ServerAcceptingClientsGate;
	}

	TFunction<bool(const UWorld&)> SetServerAcceptingClientsGate(TFunction<bool(const UWorld&)> Gate)
	{
		check(IsInGameThread());
		Swap(Gate, Private::ServerAcceptingClientsGate);
		return Gate;
	}

	bool IsServerAcceptingClients(const UWorld& World)
	{
		check(IsInGameThread());
		return !Private::ServerAcceptingClientsGate || Private::ServerAcceptingClientsGate(World);
	}
}
