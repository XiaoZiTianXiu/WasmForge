// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

using UnrealBuildTool;

public class BlueprintToolsets : ModuleRules
{
	public BlueprintToolsets(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

		// UBlueprintGraphEditor is BlueprintEditorLibrary's Python-facing Blueprint graph editing
		// API - a UCLASS reflected for the Python bridge, but its header lives in that module's
		// Private folder (not part of its public C++ surface) since nothing in C++ needed it
		// before now. BlueprintToolset is the first native consumer, and reimplementing its ~40
		// operations via a different API (FBlueprintEditorUtils/FKismetEditorUtilities) would
		// risk subtle behavioral drift from the exact logic Python has relied on; reaching into
		// the private header directly preserves 1:1 parity at the cost of a private-header
		// dependency on another module (the same tradeoff the porting playbook calls out for
		// cross-plugin private-header access). The Blueprint graph DSL composes and splits node references
		// through BlueprintReferences/BlueprintReferenceGrammar.h from the same folder.
		PrivateIncludePaths.Add(System.IO.Path.Combine(EngineDirectory, "Source", "Editor", "BlueprintEditorLibrary", "Private"));

		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
				"CoreUObject",
				"Engine",
				"GraphDsl",
				"ToolsetRegistry",
			}
		);

		/** Kismet access for the DSL's native operations provider, and for BlueprintToolset's
		 *  asset, graph, and component operations. */
		PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"AssetRegistry",
				"AssetTools",
				"BlueprintEditorLibrary",
				"BlueprintGraph",
				"GraphEditor",
				/** Conformance tests register a native tag to exercise gameplay-tag switches.
				 *  The product code touches tag switches only through reflection. */
				"GameplayTags",
				// Conformance tests place input key nodes directly, which takes an FKey.
				"InputCore",
				"Json",
				// Conformance tests give a widget animation the movie scene the designer creates with it.
				"MovieScene",
				"SubobjectDataInterface",
				"ToolsetCore",
				"ToolsetRegistryEditor",
				/** Widget Blueprints are served: the DSL refuses their designer data by name, and
				 *  conformance tests build widget trees and animations. */
				"UMG",
				"UMGEditor",
				"UnrealEd",
			}
		);
	}
}
