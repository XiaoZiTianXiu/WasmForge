// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;
using Microsoft.Extensions.Logging;

[SupportedPlatforms("Win64")]
public class LiveCodingConsoleTarget : TargetRules
{
	public LiveCodingConsoleTarget(TargetInfo Target) : base(Target)
	{
		bool UseLiveCoding2ToNotGetCompileWarning = LiveCoding.UseLiveCoding2;
		if (UseLiveCoding2ToNotGetCompileWarning)
		{
			// LC2 makes LiveCodingConsole incompatible. setting this bool hides the module from 
			// -TargetType=X auto-discovery so that rules-assembly enumeration (e.g. GetTargetNameByType)
			// doesn't throw for runs that resolve targets by type rather than by name.
			bExplicitTargetForType = true;

			// An explicit "build LiveCodingConsole" attempt on an LC2 branch should still fail loudly.
			// Enumeration passes Arguments == null; genuine build invocations always carry the command line.
			if (Target.Arguments != null && !bGenerateProjectFiles)
			{
				throw new BuildException("ERROR: LiveCodingConsole is not used when LiveCoding2 is enabled."
					+ " You should not build this target.");
			}
		}

		Type = TargetType.Program;
		LinkType = TargetLinkType.Monolithic;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		LaunchModuleName = "LiveCodingConsole";

		bBuildDeveloperTools = false;
		bCompileWithPluginSupport = true;
		bIncludePluginsForTargetPlatforms = true;
		bWithLiveCoding = true;

		// Editor-only data, however, is needed
		bBuildWithEditorOnlyData = true;

		// Currently this app is not linking against the engine, so we'll compile out references from Core to the rest of the engine
		bCompileAgainstApplicationCore = true;
		bCompileAgainstCoreUObject = true;
		bCompileAgainstEngine = false;

		// ICU is needed for regex during click to source code
		bCompileICU = true;
	}
}
