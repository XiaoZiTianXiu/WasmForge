// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using System.Linq;

namespace UnrealBuildTool.Rules
{
	public class GameInputBase : ModuleRules
	{
		/**
		 * Conditions which are required for this build target to have support for the GameInput library.
		 */
		protected virtual bool HasGameInputSupport => Target.Platform.IsInGroup(UnrealPlatformGroup.Windows);

		/**
		 * True if this target supports the use of NuGet version of the Game Input library.
		 * Some platforms may only support the GDK version of the header file right now.
		 */
		protected virtual bool bSupportsNuGetLibrary => Target.Platform.IsInGroup(UnrealPlatformGroup.Windows);

		/**
		* True on platforms which support the "Dynamic Latency Input" API of Game Input.
		*/
		protected virtual bool bSupportsDynamicLatencyInput => false;

		/**
		 * True on platforms which support Haptics through game input.
		 */
		protected virtual bool bSupportsHapticDevices => true;


		public GameInputBase(ReadOnlyTargetRules Target) : base(Target)
		{
			// Enable truncation warnings in this plugin
			CppCompileWarningSettings.UnsafeTypeCastWarningLevel = WarningLevel.Error;

			// Uncomment this line to make for easier debugging
			//OptimizeCode = CodeOptimization.Never;

			PublicDependencyModuleNames.AddRange(
				new string[]
				{
					"Core",
					"ApplicationCore",
					"SlateCore",
					"Slate",
					"Engine",
					"InputCore",
					"InputDevice",				
					"CoreUObject",
					"DeveloperSettings",
					// AudioExtensions is always a public dep because UGameInputHapticEndpointSettings (UCLASS)
					// must not be inside preprocessor blocks per UHT requirements.
					"AudioExtensions",
				}
			);
			
			// Define this as 0 in the base module to avoid compilation errors when building
			// without any Game Input support. It is up to the platform-specific submodules to define 
			PublicDefinitions.Add("GAME_INPUT_SUPPORT=" + (HasGameInputSupport ? "1" : "0"));			

			PublicDefinitions.Add("UE_GAME_INPUT_SUPPORTS_DLI=" + (HasGameInputSupport && bSupportsDynamicLatencyInput ? "1" : "0"));
			PublicDefinitions.Add("UE_GAME_INPUT_SUPPORTS_HAPTICS=" + (HasGameInputSupport && bSupportsHapticDevices ? "1" : "0"));
			
			// Give platforms extensions a chance to add any required dependencies that may be necessary to compile game input
			if (HasGameInputSupport)
			{				
				if (bSupportsNuGetLibrary)
				{
					PublicDependencyModuleNames.Add("GameInputLibrary");
				}
			}

			// WASAPI and audio mixer dependencies for haptic audio support
			if (bSupportsHapticDevices && HasGameInputSupport)
			{
				PrivateDependencyModuleNames.AddRange(new string[] { "AudioMixerCore", "AudioMixer" });

				if (Target.Platform.IsInGroup(UnrealPlatformGroup.Windows))
				{
					// FScopedCoInitialize lives here; also provides a shared MM device enumeration surface.
					PrivateDependencyModuleNames.Add("WindowsMMDeviceEnumeration");

					// WASAPI / MMDevice API linkage. combaseapi (CoCreateInstance, CoTaskMemFree) and
					// audioclient come from the Windows SDK implicit libs, but mmdevapi.lib exposes
					// MMDeviceEnumerator's CLSID and IMMDevice vtable — link it explicitly.
					PublicSystemLibraries.AddRange(new string[] { "mmdevapi.lib", "Avrt.lib" });
				}
			}
		}
	}
}
