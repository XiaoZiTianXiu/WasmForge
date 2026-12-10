// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// No socket subsystem in the browser (Private/SocketSubsystemWasm.cpp).

using UnrealBuildTool;

public class Sockets_Wasm : Sockets
{
	public Sockets_Wasm(ReadOnlyTargetRules Target) : base(Target)
	{
	}
}
