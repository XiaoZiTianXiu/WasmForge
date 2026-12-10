// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealBuildTool.Rules
{
	public class TraceBasedDebuggers : ModuleRules
	{
		public TraceBasedDebuggers(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"CoreUObject",
					"Messaging",
					"MessagingCommon",
					"TraceLog"
				}
				);

			bAllowUETypesInNamespaces = true;
			CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;

			if (AreTraceBasedDebuggersSupported(Target))
			{
				PublicDefinitions.Add("WITH_TRACE_BASED_DEBUGGERS=1");
			}
			else
			{
				PublicDefinitions.Add("WITH_TRACE_BASED_DEBUGGERS=0");
			}
		}
	}
}
