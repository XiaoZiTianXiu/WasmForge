// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class ProvenanceC2PA : ModuleRules
{
	public ProvenanceC2PA(ReadOnlyTargetRules Target) : base(Target)
	{
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
			}
		);

		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetProvenance",
				"C2paLib",
				"DeveloperSettings",
				"Json",
				// SHA-256, for the hashes that tie a sensitive value stored in a backend to its manifest.
				"PlatformCrypto",
				"PlatformCryptoContext",
				"PlatformCryptoTypes",
				"Projects",
				"CoreUObject"
			}
		);

		// Generates the local key and certificates that signing is set up with when nothing is configured.
		AddEngineThirdPartyPrivateStaticDependencies(Target, "OpenSSL");

		// Only the prototypes under CreationPrototype/ need these: they drive provenance by hand from the console,
		// prompting for real files through the editor's dialogs. Nothing in Implementation/ may depend on them.
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetRegistry",
				"AssetTools",
				"DesktopPlatform",
				"Engine",
				"Slate",
				"UnrealEd",
			}
		);

		// C2paLib stages libc2pa_c.so on Linux without linking it, so the c2pa_* calls stay undefined until the module loads it.
		// Call them directly: taking one's address binds it when the module loads, before the library is there.
		if (Target.Platform == UnrealTargetPlatform.Linux)
		{
			bIgnoreUnresolvedSymbols = true;
		}
	}
}
