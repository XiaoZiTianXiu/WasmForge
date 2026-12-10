// Copyright Epic Games, Inc. All Rights Reserved.

using System.IO;
using UnrealBuildTool;

public class C2paLib : ModuleRules
{
	/**
	 * The c2pa-rs release the vendored binaries come from. Bump it together with them: code that works around behaviour of
	 * a specific release static_asserts on UE_C2PA_LIB_VERSION, so a bump stops the build there until it is reviewed.
	 */
	private const string LibraryVersion = "v0.91.1";

	public C2paLib(ReadOnlyTargetRules Target) : base(Target)
	{
		Type = ModuleType.External;

		PublicSystemIncludePaths.Add(Path.Combine(ModuleDirectory, "include"));
		PublicDefinitions.Add("UE_C2PA_LIB_VERSION=\"" + LibraryVersion + "\"");

		bool bIsPlatformAdded = AddLibraryForPlatform(Target);
		PublicDefinitions.Add("WITH_C2PA=" + (bIsPlatformAdded ? "1" : "0"));
	}

	/** @return Whether the library is available on the target platform. */
	private bool AddLibraryForPlatform(ReadOnlyTargetRules Target)
	{
		if (Target.Platform == UnrealTargetPlatform.Win64)
		{
			// arm64ec reports x64 here on purpose: it is x64 ABI compatible, so it links the x64 import library and loads
			// the x64 DLL.
			return AddWin64Library(Target.Architecture.WindowsLibDir);
		}
		if (Target.Platform == UnrealTargetPlatform.Mac)
		{
			return AddMacLibrary();
		}
		if (Target.Platform == UnrealTargetPlatform.Linux)
		{
			return AddLinuxLibrary();
		}

		// Everywhere else the library is absent rather than broken, so dependents keep compiling and branch on WITH_C2PA instead.
		return false;
	}

	private bool AddWin64Library(string ArchitectureDirectory)
	{
		string ImportLibrary = Path.Combine(ModuleDirectory, "lib", "Win64", ArchitectureDirectory, "c2pa_c.dll.lib");
		if (!File.Exists(ImportLibrary))
		{
			return false;
		}

		PublicAdditionalLibraries.Add(ImportLibrary);

		// Delay loading lets the module decide when to bind, and lets a build without the DLL staged fail at a guard instead
		// of at process start.
		PublicDelayLoadDLLs.Add("c2pa_c.dll");
		AddRuntimeLibrary(GetLibraryRelativePath(Path.Combine("Win64", ArchitectureDirectory), "c2pa_c.dll"));
		return true;
	}

	private bool AddMacLibrary()
	{
		// Universal binary, so x64 and arm64 share it.
		string RelativePath = GetLibraryRelativePath("Mac", "libc2pa_c.dylib");
		string Library = Path.Combine(PluginDirectory, RelativePath);
		if (!File.Exists(Library))
		{
			return false;
		}

		// A delay-loaded dylib is weak linked, so as on Win64 a missing one fails at the module's guard instead of at load.
		PublicDelayLoadDLLs.Add(Library);
		AddRuntimeLibrary(RelativePath);
		return true;
	}

	private bool AddLinuxLibrary()
	{
		string RelativePath = GetLibraryRelativePath("Linux", "libc2pa_c.so");
		if (!File.Exists(Path.Combine(PluginDirectory, RelativePath)))
		{
			return false;
		}

		// The upstream .so needs glibc 2.34 or newer: it is built on ubuntu-latest and imports pthread_* and dlsym at
		// GLIBC_2.34, while UE's Linux toolchain targets glibc 2.28. So it is staged but not linked. On an older glibc the
		// module's GetDllHandle then fails and C2PA stays unregistered, instead of the whole module failing to load.
		// Unlinked, the c2pa_* calls bind lazily against the library GetDllHandle loads with RTLD_GLOBAL, so calling one
		// before that load aborts the process. A dependent must set bIgnoreUnresolvedSymbols on Linux, or its link fails.
		AddRuntimeLibrary(RelativePath);
		return true;
	}

	/** Stages the library and tells the module where to load it from. */
	private void AddRuntimeLibrary(string RelativePath)
	{
		RuntimeDependencies.Add(Path.Combine(PluginDirectory, RelativePath));
		PublicDefinitions.Add("C2PA_DLL_RELATIVE_PATH=\"" + RelativePath + "\"");
	}

	/** @return The library's path relative to the plugin directory, with forward slashes so it can be baked into a define. */
	private static string GetLibraryRelativePath(string PlatformDirectory, string FileName)
	{
		return Path.Combine("Binaries", "ThirdParty", "C2paLib", PlatformDirectory, FileName).Replace('\\', '/');
	}
}
