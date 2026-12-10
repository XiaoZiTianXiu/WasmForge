// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using System.IO;

public class DatasmithCADWorker : ModuleRules
{
	public DatasmithCADWorker(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicIncludePathModuleNames.Add("Launch");

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"Projects",
				"ApplicationCore",
				"Sockets",
				"DatasmithDispatcher",
				"CADInterfaces",
				"CADTools",
			}
		);
	}
}
