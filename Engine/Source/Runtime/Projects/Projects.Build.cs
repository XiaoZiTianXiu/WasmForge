// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;

namespace UnrealBuildTool.Rules
{
	public class Projects : ModuleRules
	{
		public Projects(ReadOnlyTargetRules Target) : base(Target)
		{
			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"Json",
				}
			);

			// Monolithic and non-editor builds compile in the enabled/disabled plugins. Non-monolithic editor builds save them in the plugin receipt to avoid invalidating the shared build environment.
			bCompileAsProjectModuleForSharedMonolithic = true;

			if ((Target.Type == TargetType.Editor) && (Target.BuildEnvironment == TargetBuildEnvironment.Shared) && (Target.LinkType != TargetLinkType.Monolithic))
			{
				PublicDefinitions.Add("READ_TARGET_ENABLED_PLUGINS_FROM_RECEIPT=1");

				// Include DesktopPlatform to work with the target receipt which contains the enabled/disabled plugins
				PrivateDependencyModuleNames.AddRange(
					new string[]
					{
						"DesktopPlatform"
					}
				);
			}
			else
			{
				PublicDefinitions.Add("READ_TARGET_ENABLED_PLUGINS_FROM_RECEIPT=0");

				// Without this module's source an installed engine uses the precompiled library, which holds the engine target's plugin lists
				if (bUsePrecompiled && Target.LinkType == TargetLinkType.Monolithic && Target.ProjectFile != null && (Target.EnablePlugins.Count > 0 || Target.DisablePlugins.Count > 0) && !Directory.EnumerateFiles(ModuleDirectory, "*.cpp", SearchOption.AllDirectories).Any())
				{
					throw new BuildException($"{Target.Name} sets EnablePlugins or DisablePlugins, which need the Projects module compiled for this target, but its source is not installed ({ModuleDirectory}). Install the engine source, or remove EnablePlugins and DisablePlugins from the target and set each plugin's \"Enabled\" value in {Target.ProjectFile}.");
				}

				List<string> EnabledPluginStrings = new List<string>();
				foreach(string EnablePlugin in Target.EnablePlugins)
				{
					EnabledPluginStrings.Add($"TEXT(\"{EnablePlugin}\")");
				}
				EnabledPluginStrings.Sort();
				PrivateDefinitions.Add(String.Format("UBT_TARGET_ENABLED_PLUGINS={0}", String.Join(", ", EnabledPluginStrings)));

				List<string> DisabledPluginStrings = new List<string>();
				foreach(string DisablePlugin in Target.DisablePlugins)
				{
					DisabledPluginStrings.Add($"TEXT(\"{DisablePlugin}\")");
				}
				DisabledPluginStrings.Sort();
				PrivateDefinitions.Add(String.Format("UBT_TARGET_DISABLED_PLUGINS={0}", String.Join(", ", DisabledPluginStrings)));

				// UE 5.9: the plugin dependencies the target's ShouldIgnorePluginDependency dropped, as "Plugin:Referenced"
				// pairs, so FPluginManager does not enable at run time a plugin UBT did not build. Empty for stock targets.
				List<string> IgnoredDependencyStrings = new List<string>();
				foreach (string IgnoredPair in Target.IgnoredPluginDependencyPairs)
				{
					IgnoredDependencyStrings.Add($"TEXT(\"{IgnoredPair}\")");
				}
				IgnoredDependencyStrings.Sort(StringComparer.Ordinal);
				PrivateDefinitions.Add(String.Format("UBT_TARGET_IGNORED_PLUGIN_DEPENDENCIES={0}", String.Join(", ", IgnoredDependencyStrings)));
			}

			if (Target.bIncludePluginsForTargetPlatforms)
			{
				PublicDefinitions.Add("LOAD_PLUGINS_FOR_TARGET_PLATFORMS=1");
			}
			else
			{
				PublicDefinitions.Add("LOAD_PLUGINS_FOR_TARGET_PLATFORMS=0");
			}

			CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;
		}
	}
}
