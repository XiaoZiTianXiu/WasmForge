// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
using System;
using Microsoft.Win32;

namespace UnrealBuildTool.Rules
{
	public class VisualStudioCodeSourceCodeAccess : ModuleRules
	{
		public VisualStudioCodeSourceCodeAccess(ReadOnlyTargetRules Target) : base(Target)
		{
			bRequiresPlatformSDK = true;
			
			PrivateDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"SourceCodeAccess",
					"DesktopPlatform",
					"Projects",
				}
			);

			if (Target.bBuildEditor)
			{
				PrivateDependencyModuleNames.Add("HotReload");
			}

			bool bHasVisualStudioDTE = false;
			try
			{
				{
					// Interrogate the Win32 registry
					string DTEKey = null;
					switch (Target.WindowsPlatform.ToolChain)
					{
						case WindowsCompiler.VisualStudio2022:
							DTEKey = "VisualStudio.DTE.17.0";
							break;
						default:
							throw new Exception("Unknown visual studio version when mapping to DTEKey: " +
												Target.WindowsPlatform.ToolChain.ToString());
					}
					if (OperatingSystem.IsWindows())
					{
						bHasVisualStudioDTE = RegistryKey.OpenBaseKey(RegistryHive.ClassesRoot, RegistryView.Registry32).OpenSubKey(DTEKey) != null;
					}
				}
			}
			catch
			{
				bHasVisualStudioDTE = false;
			}

			if (bHasVisualStudioDTE)
			{
				PublicDefinitions.Add("VSACCESSOR_HAS_DTE=1");
			}
			else
			{
				PublicDefinitions.Add("VSACCESSOR_HAS_DTE=0");
			}

			bBuildLocallyWithSNDBS = true;

			ShortName = "VSCSCA";
		}
	}
}
