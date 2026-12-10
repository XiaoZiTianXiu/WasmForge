// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class RPCBase : ModuleRules
{
	public RPCBase(ReadOnlyTargetRules target) : base(target)
	{
		PrivateDependencyModuleNames.AddRange(
		[
			"Core",
			"CoreUObject",
			"Json"
		]);

		if (Target.Configuration < UnrealTargetConfiguration.Shipping)
		{
			PublicDependencyModuleNames.Add("ExternalRpcRegistry");
			PublicDependencyModuleNames.Add("HTTPServer");
			PublicDefinitions.Add("WITH_RPC_REGISTRY=1");
		}
		else
		{
			PublicDefinitions.Add("WITH_RPC_REGISTRY=0");
		}
	}
}