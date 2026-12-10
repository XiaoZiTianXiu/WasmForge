// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// ICMP on Wasm: no pings (PLATFORM_SUPPORTS_ICMP 0), only the byte-order helpers
// UDPPing.cpp links against (Private/IcmpWasm.cpp).

using UnrealBuildTool;

public class Icmp_Wasm : Icmp
{
	public Icmp_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
	}
}
