// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.IO;
using UnrealBuildTool;

[Obsolete("Deprecated in UE5.6 - Use PlatformCryptoContext instead.")]
public class PlatformCryptoOpenSSL : ModuleRules
{
	public PlatformCryptoOpenSSL(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;
	}
}
