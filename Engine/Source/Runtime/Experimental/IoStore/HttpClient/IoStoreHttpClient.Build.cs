// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class IoStoreHttpClient : ModuleRules
{
	public IoStoreHttpClient(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.Add("Core");
		PublicDependencyModuleNames.Add("TraceLog");

		PrivateDependencyModuleNames.Add("OpenSSL");
		PrivateDefinitions.Add("IAS_HTTP_HAS_OPENSSL=1");

		CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error; 

		PrivateDependencyModuleNames.Add("nghttp2");
	}
}
