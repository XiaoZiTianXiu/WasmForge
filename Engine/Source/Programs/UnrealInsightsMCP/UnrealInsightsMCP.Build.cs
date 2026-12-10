// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class UnrealInsightsMCP : ModuleRules
{
	public UnrealInsightsMCP(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicIncludePathModuleNames.Add("Launch");

		PrivateDependencyModuleNames.Add("Core");
		PrivateDependencyModuleNames.Add("CoreUObject");
		PrivateDependencyModuleNames.Add("Json");
		PrivateDependencyModuleNames.Add("JsonUtilities");
		PrivateDependencyModuleNames.Add("Messaging");
		PrivateDependencyModuleNames.Add("Projects");
		PrivateDependencyModuleNames.Add("SessionServices");
		// Loopback TCP between the stdio proxy and the daemon.
		PrivateDependencyModuleNames.Add("Sockets");
		PrivateDependencyModuleNames.Add("TraceAnalysis");
		PrivateDependencyModuleNames.Add("TraceServices");
		// The live trace tools: MessageBus trace control, hosted in the daemon. UdpMessaging is linked as a plain module,
		// so plugin support stays off and no .uplugin needs editing: the ProgramAllowList in UdpMessaging.uplugin filters
		// only the modules UBT adds for an enabled plugin, not a module named as a dependency.
		PrivateDependencyModuleNames.Add("UdpMessaging");

		// TODO: Replace this private include path with public factory functions in TraceServices::AnalyzerFactories.h.
		// Required for: FMemoryProvider, FMetadataProvider, FAllocationsProvider, FLogProvider, and their analyzers.
		PrivateIncludePaths.Add(System.IO.Path.Combine(EngineDirectory, "Source/Developer/TraceServices/Private"));

		// Role-based folder taxonomy. Includes are bare filenames
		// resolved through this list, so relocating a file never changes an #include statement;
		// every live Private/ subfolder must be listed here.
		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "Private/Analysis"));
		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "Private/Export"));
		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "Private/Host"));
		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "Private/Live"));
		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "Private/Server"));
		PrivateIncludePaths.Add(System.IO.Path.Combine(ModuleDirectory, "Private/Protocol"));
	}
}
