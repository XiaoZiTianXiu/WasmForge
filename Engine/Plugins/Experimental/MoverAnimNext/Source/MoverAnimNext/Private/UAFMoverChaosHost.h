// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

namespace UE::UAF::Mover
{
	// Registers and unregisters the simulation host for UChaosMoverSimulation
	void RegisterChaosHostFactory();
	void UnregisterChaosHostFactory();
}
