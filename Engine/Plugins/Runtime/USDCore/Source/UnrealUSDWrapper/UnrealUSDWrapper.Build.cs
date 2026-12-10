// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Linq;
using System.IO;
using System.Collections.Generic;

namespace UnrealBuildTool.Rules
{
	public class UnrealUSDWrapper : ModuleRules
	{
		// Attention: When you include UnrealUSDWrapper as a dependency and include USDMemory.h, use the USD scoped allocs or IMPLEMENT_MODULE_USD
		// within your module, make sure that you call CheckAndSetupUsdSdk so that your module is properly setup for USD use.
		public static bool CheckAndSetupUsdSdk(ReadOnlyTargetRules Target, ModuleRules Module)
		{
			// Must be set to true if the USD SDK was compiled with PXR_ENABLE_RUNTIME_MEMORY_OVERLOADS=ON
			// Only relevant on Windows since on Linux/Mac, the UE allocators will always be used
			bool bEnableUEAllocatorsInUSD = true;
			bool bIsUsdSdkEnabled = EnableUsdSdk(Target, Module);
			
			// Only Windows require memory overloads in the USD SDK
			bool bPlatformNeedsUsdMemoryOverloads = Target.Platform == UnrealTargetPlatform.Win64;
			bool bEnableUsdMemoryOverloads = bIsUsdSdkEnabled && bEnableUEAllocatorsInUSD && bPlatformNeedsUsdMemoryOverloads;
			Module.PublicDefinitions.Add("ENABLE_USD_MEMORY_OVERLOADS=" + (bEnableUsdMemoryOverloads ? "1" : "0"));

			Module.PublicDefinitions.Add("USD_MERGED_MODULES=" + (Target.bMergeModules ? "1" : "0"));
			// Only when the USD SDK is in use: with it disabled the module has no USD code and must keep core's operator new/delete,
			// otherwise objects it hands to the engine (e.g. deferred UScriptStruct ops) are allocated with the system heap but freed
			// with the engine allocator, which crashes at exit.
			if (!Target.bMergeModules && bIsUsdSdkEnabled && !bEnableUsdMemoryOverloads && bPlatformNeedsUsdMemoryOverloads)
			{
				Module.PrivateDefinitions.Add("SUPPRESS_PER_MODULE_INLINE_FILE"); // This module does not use core's standard operator new/delete overloads
			}

			return bIsUsdSdkEnabled;
		}

		public UnrealUSDWrapper(ReadOnlyTargetRules Target) : base(Target)
		{
			bUseRTTI = true;

			PublicDependencyModuleNames.AddRange(
				new string[] {
					"CinematicCamera",
					"Core",
					"CoreUObject",
					"Engine",
					"IntelTBB",
					"Projects", // For plugin manager within UnrealUSDWrapper.cpp
					"USDClasses"
				}
			);

			bool bIsUsdSdkEnabled = CheckAndSetupUsdSdk(Target, this);

			// Temporarily disabled runtime USD support until Mac and Linux dynamic linking issues are resolved
			if (bIsUsdSdkEnabled && (Target.Type == TargetType.Editor || Target.Platform == UnrealTargetPlatform.Win64))
			{
				PublicDependencyModuleNames.Add("Python3");

				PublicDefinitions.Add("USE_USD_SDK=1");
				PublicDefinitions.Add("ENABLE_USD_DEBUG_PATH=0");

				string ThirdPartyUSDDirectory = GetThirdPartyUsdDirectory(this);
				string USDIncludeDirectory = Path.Combine(ThirdPartyUSDDirectory, "include");

				// The libraries come from the OpenUSD build for the selected Python (see GetUsdSdkSubDir); the headers are shared
				string USDSdkSubDir = GetUsdSdkSubDir(Target, this);
				string USDBuildDirectory = Path.Combine(ThirdPartyUSDDirectory, USDSdkSubDir);
				PrivateDefinitions.Add("UE_USD_SDK_SUBDIR=\"" + USDSdkSubDir + "\"");

				var Python = Python3Versions.Select(Target);
				var PythonSourceTPSDir = Python.SourceDir;
				var PythonBinaryTPSDir = Python.BinaryDir;

				if (Target.Platform == UnrealTargetPlatform.Win64)
				{
					PublicDefinitions.Add("USD_USES_SYSTEM_MALLOC=1");

					// Python3
					string ArchDir = (Target.Architecture == UnrealArch.Arm64) ? "arm64" : "";
					PublicSystemIncludePaths.Add(Path.Combine(PythonSourceTPSDir, "include"));
					PublicSystemLibraryPaths.Add(Path.Combine(PythonSourceTPSDir, "libs"));
					RuntimeDependencies.Add(Path.Combine("$(TargetOutputDir)", ArchDir, Python.WindowsDll), Path.Combine(PythonBinaryTPSDir, Python.WindowsDll));

					// USD
					PublicSystemIncludePaths.Add(USDIncludeDirectory);
					string USDLibDir = Path.Combine(
						USDBuildDirectory,
						"VS" + Target.WindowsPlatform.GetVisualStudioCompilerVersionName(),
						Target.Architecture.WindowsLibDir,
						"lib");
					PublicSystemLibraryPaths.Add(USDLibDir);
					foreach (string UsdLib in Directory.EnumerateFiles(USDLibDir, "*.lib", SearchOption.AllDirectories))
					{
						PublicAdditionalLibraries.Add(UsdLib);
					}
					string USDBinDir = Path.Combine(
						USDBuildDirectory,
						"VS" + Target.WindowsPlatform.GetVisualStudioCompilerVersionName(),
						Target.Architecture.WindowsLibDir,
						"bin");
					foreach (string UsdDll in Directory.EnumerateFiles(USDBinDir, "*.dll", SearchOption.AllDirectories))
					{
						// We can't delay-load the USD dlls as they contain data and vtables: They need to be next to the executable and implicitly linked
						RuntimeDependencies.Add(Path.Combine("$(TargetOutputDir)", Path.GetFileName(UsdDll)), UsdDll);
					}

					// If OpenUSD was rebuilt with debug information, add the .pdb files as well
					foreach (string UsdPdb in Directory.EnumerateFiles(USDBinDir, "*.pdb", SearchOption.AllDirectories))
					{
						RuntimeDependencies.Add(Path.Combine("$(TargetOutputDir)", Path.GetFileName(UsdPdb)), UsdPdb, StagedFileType.DebugNonUFS);
					}
				}
				else if (Target.Platform == UnrealTargetPlatform.Linux)
				{
					PublicDefinitions.Add("USD_USES_SYSTEM_MALLOC=0"); // USD uses tbb malloc on Linux

					// Python3
					PublicSystemIncludePaths.Add(Path.Combine(PythonSourceTPSDir, "include"));
					PublicSystemLibraryPaths.Add(Path.Combine(PythonBinaryTPSDir, "lib"));
					PrivateRuntimeLibraryPaths.Add(Path.Combine(PythonBinaryTPSDir, "bin"));
					RuntimeDependencies.Add(Path.Combine(PythonBinaryTPSDir, "bin", Python.UnixExecutableName));

					// USD
					PublicSystemIncludePaths.Add(USDIncludeDirectory);
					string USDLibDir = Path.Combine(
						USDBuildDirectory,
						"Unix",
						Target.Architecture.LinuxName,
						"lib");
					PrivateRuntimeLibraryPaths.Add(USDLibDir);
					foreach (string LibPath in Directory.EnumerateFiles(USDLibDir, "*.so", SearchOption.AllDirectories))
					{
						PublicAdditionalLibraries.Add(LibPath);
						RuntimeDependencies.Add(LibPath);
					}
					// Redirect plugInfo.json to Plugin/Binaries for the editor, but leave them pointing at the executable folder otherwise
					// (which is the default when USE_LIBRARIES_FROM_PLUGIN_FOLDER is not defined)
					if (Target.Type == TargetType.Editor && (Target.BuildEnvironment != TargetBuildEnvironment.Unique))
					{
						PublicDefinitions.Add("USE_LIBRARIES_FROM_PLUGIN_FOLDER=1");
					}
				}
				else if (Target.Platform == UnrealTargetPlatform.Mac)
				{
					PublicDefinitions.Add("USD_USES_SYSTEM_MALLOC=0");

					List<string> RuntimeModulePaths = new List<string>();

					// Python3
					PublicSystemIncludePaths.Add(Path.Combine(PythonSourceTPSDir, "include"));
					PublicSystemLibraryPaths.Add(Path.Combine(PythonBinaryTPSDir, "lib"));
					PrivateRuntimeLibraryPaths.Add(Path.Combine(PythonBinaryTPSDir, "bin"));
					RuntimeModulePaths.Add(Python.MacDylib);

					// USD
					PublicSystemIncludePaths.Add(USDIncludeDirectory);
					string USDLibDir = Path.Combine(
						USDBuildDirectory,
						"Mac",
						"lib");
					foreach (string LibPath in Directory.EnumerateFiles(USDLibDir, "*.dylib", SearchOption.AllDirectories))
					{
						RuntimeModulePaths.Add(LibPath);
					}

					foreach (string RuntimeModulePath in RuntimeModulePaths)
					{
						if (!File.Exists(RuntimeModulePath))
						{
							string Err = string.Format("USD SDK module '{0}' not found.", RuntimeModulePath);
							System.Console.WriteLine(Err);
							throw new BuildException(Err);
						}

						PublicDelayLoadDLLs.Add(RuntimeModulePath);
						RuntimeDependencies.Add(RuntimeModulePath);
					}
					// Redirect plugInfo.json to Plugin/Binaries for the editor, but leave them pointing at the executable folder otherwise
					// (which is the default when USE_LIBRARIES_FROM_PLUGIN_FOLDER is not defined)
					if (Target.Type == TargetType.Editor && (Target.BuildEnvironment != TargetBuildEnvironment.Unique))
					{
						PublicDefinitions.Add("USE_LIBRARIES_FROM_PLUGIN_FOLDER=1");
					}
				}

				// Move UsdResources to <Target>/Binaries/ThirdParty/UsdResources. UnrealUSDWrapper.cpp will expect them to be there
				RuntimeDependencies.Add(
					Path.Combine("$(TargetOutputDir)", "..", "ThirdParty", "USD", "UsdResources", Target.Platform.ToString()),
					Path.Combine("$(PluginDir)", "Resources", "UsdResources", Target.Platform.ToString(), "...")
				);
			}
			else
			{
				PublicDefinitions.Add("USE_USD_SDK=0");
				PublicDefinitions.Add("USD_USES_SYSTEM_MALLOC=0");
			}
		}

		// Engine/Plugins/Runtime/USDCore/Source/ThirdParty/USD, from any module that calls CheckAndSetupUsdSdk
		static string GetThirdPartyUsdDirectory(ModuleRules Module)
		{
			return Path.GetFullPath(Path.Combine(Module.GetModuleDirectory("UnrealUSDWrapper"), "..", "ThirdParty", "USD"));
		}

		// The platform's library folder inside one OpenUSD build, or null on platforms with no OpenUSD build
		static string GetUsdLibDirectory(ReadOnlyTargetRules Target, string USDBuildDirectory)
		{
			if (Target.Platform == UnrealTargetPlatform.Win64)
			{
				return Path.Combine(USDBuildDirectory, "VS" + Target.WindowsPlatform.GetVisualStudioCompilerVersionName(), Target.Architecture.WindowsLibDir, "lib");
			}
			if (Target.Platform == UnrealTargetPlatform.Linux)
			{
				return Path.Combine(USDBuildDirectory, "Unix", Target.Architecture.LinuxName, "lib");
			}
			if (Target.Platform == UnrealTargetPlatform.Mac)
			{
				return Path.Combine(USDBuildDirectory, "Mac", "lib");
			}
			return null;
		}

		// The folder under ThirdParty/USD with the OpenUSD build for the selected Python, side by side like Python3 itself:
		// "" (ThirdParty/USD) for the unversioned build, which belongs to the Python whose DIR_ is "." in
		// Engine/Source/ThirdParty/Python3/PythonVersions.txt, or the version's DIR_ (e.g. "3.13") when ThirdParty/USD/<DIR_>
		// has a build for this platform. Null when there's no build for the selected Python, or its libraries aren't there,
		// so USD is disabled rather than failing the build; a versioned Python never falls back to the unversioned build.
		// BuildForWindows.bat, BuildForMac.command and BuildForLinux.sh install a build into the same folder.
		public static string GetUsdSdkSubDir(ReadOnlyTargetRules Target, ModuleRules Module)
		{
			var Python = Python3Versions.Select(Target);
			string ThirdPartyUSDDirectory = GetThirdPartyUsdDirectory(Module);
			if (Python.Dir != ".")
			{
				string VersionedLibDirectory = GetUsdLibDirectory(Target, Path.Combine(ThirdPartyUSDDirectory, Python.Dir));
				return (VersionedLibDirectory != null && Directory.Exists(VersionedLibDirectory)) ? Python.Dir : null;
			}
			// Platforms with no OpenUSD build (null) keep their old behaviour; the others need the unversioned libraries in place
			string UnversionedLibDirectory = GetUsdLibDirectory(Target, ThirdPartyUSDDirectory);
			return (UnversionedLibDirectory == null || Directory.Exists(UnversionedLibDirectory)) ? "" : null;
		}

		static bool EnableUsdSdk(ReadOnlyTargetRules Target, ModuleRules Module)
		{
			// USD SDK has been built against Python 3 and won't launch if the editor is using Python 2

			bool bEnableUsdSdk = (
				Target.WindowsPlatform.Compiler != WindowsCompiler.Intel &&
				Target.StaticAnalyzer == StaticAnalyzer.None
			);

			// Don't enable USD when running the include tool because it has issues parsing Boost headers
			if (Target.GlobalDefinitions.Contains("UE_INCLUDE_TOOL=1"))
			{
				bEnableUsdSdk = false;
			}

			if (!Target.bCompilePython)
			{
				bEnableUsdSdk = false;
			}

			// Each OpenUSD build (usd_python and the pxr modules) is made against one Python version. With no build for the
			// selected version (see GetUsdSdkSubDir) USD is disabled, since loading another build would bring a second Python
			// runtime into the process.
			if (bEnableUsdSdk && GetUsdSdkSubDir(Target, Module) == null)
			{
				bEnableUsdSdk = false;
			}

			// If you want to use USD in a monolithic target, you'll have to use the ANSI allocator.
			// USD always uses the ANSI C allocators directly. In a DLL UE build (so not monolithic) we can just override the operators new and delete
			// on each module with versions that use either the ANSI (so USD-compatible) allocators or the UE allocators (ModuleBoilerplate.h) when appropriate.
			// In a monolithic build we can't do that, as the primary game module will already define overrides for operator new and delete with
			// the standard UE allocators: Since we can only have one operator new/delete override on the entire monolithic executable, we can't define our own overrides.
			// Additionally, the ANSI allocator does not work properly with FMallocPoisonProxy. Consequently, FMallocPoisonProxy has to be disabled.
			// The only way around it is by forcing the ansi allocator and disabling FMallocPoisonProxy in your project's target file
			// (YourProject/Source/YourProject.Target.cs) file like this:
			//
			//		public class YourProject : TargetRules
			//		{
			//			public YourProject(TargetInfo Target) : base(Target)
			//			{
			//				...
			//				StaticAllocator = StaticAllocatorType.Ansi;
			//				GlobalDefinitions.Add("UE_USE_MALLOC_FILL_BYTES=0");
			//				...
			//			}
			//		}
			//
			// This will force the entire built executable to use the ANSI C allocators for everything (by disabling the UE overrides in ModuleBoilerplate.h) while
			// FMallocPoisonProxy is disabled, and so UE and USD allocations will be compatible.
			// Note that by that point everything will be using the USD-compatible ANSI allocators anyway, so our overrides in USDMemory.h are also disabled, as they're unnecessary.
			// Also note that we're forced to use dynamic linking for monolithic targets mainly because static linking the USD libraries disables support for user USD plugins, and secondly
			// because those static libraries would need to be linked with the --whole-archive argument, and there is currently no standard way of doing that in UE.
			bool bIsGameOrMonolithic = Target.LinkType == TargetLinkType.Monolithic || Target.Type == TargetType.Client || Target.Type == TargetType.Server || Target.Type == TargetType.Game;
			if (bEnableUsdSdk &&
				bIsGameOrMonolithic &&
				((Target.StaticAllocator != StaticAllocatorType.Ansi) || !Target.GlobalDefinitions.Contains("UE_USE_MALLOC_FILL_BYTES=0"))
			)
			{
				Module.PublicDefinitions.Add("USD_FORCE_DISABLED=1");
				bEnableUsdSdk = false;
			}
			else
			{
				Module.PublicDefinitions.Add("USD_FORCE_DISABLED=0");
			}

			return bEnableUsdSdk;
		}
	}
}
