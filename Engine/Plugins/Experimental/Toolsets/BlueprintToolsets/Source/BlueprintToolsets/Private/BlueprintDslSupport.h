// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Containers/UnrealString.h"

class UBlueprint;
class UClass;
class UEdGraph;
class ULevel;

// Which Blueprint classes and graphs the Blueprint Graph DSL serves.
namespace UE::BlueprintDsl
{
	/** Whether the dialect serves Blueprints of this class: exactly UBlueprint or ULevelScriptBlueprint,
	 *  or one of the listed subclasses whose graphs are plain K2 script, such as Widget Blueprints, and the Animation Blueprint, of which only the K2 graphs are served. */
	bool IsServedBlueprintClass(const UClass* BlueprintClass);

	// The resolved allowlist roots; a class whose plugin is not loaded is absent.
	TArray<UClass*> GetServedBlueprintClasses();

	// User-facing names of the served classes whose plugins are loaded, "Blueprint" first.
	TArray<FString> GetServedBlueprintClassDisplayNames();

	/** Why the dialect refuses assets of AssetClass or a subclass, and where to edit them instead,
	 *  for the refused classes that are not Blueprint script; empty for any other class. */
	FString GetAssetClassRefusalReason(const UClass* AssetClass);

	// The top-level graphs: event graph pages, function graphs, and implemented interface graphs.
	TArray<UEdGraph*> GetTopLevelGraphs(const UBlueprint& Blueprint);

	// Whether Graph uses exactly the K2 schema or a listed K2 subclass schema; for a graph already known to be top-level.
	bool HasServedGraphSchema(const UEdGraph& Graph);

	// Whether Graph is one of Blueprint's top-level graphs and uses exactly the K2 schema or a listed K2 subclass schema.
	bool IsServedGraph(const UBlueprint& Blueprint, const UEdGraph& Graph);

	// The name a Widget Blueprint's widget tree is addressed by.
	inline constexpr const TCHAR* WidgetTreeName = TEXT("WidgetTree");

	/** Whether Name addresses Widget Blueprint designer data, which the DSL leaves to the designer:
	 *  the widget tree, a widget in it, or an animation. Always false for other Blueprints. */
	bool IsWidgetDesignerName(const UBlueprint& Blueprint, const FString& Name);

	/** The designer bindings (UWidgetBlueprint::Bindings) that call Graph's function, each spelled
	 *  "<Widget>.<Property>". A binding names its function by its SourcePath's last segment when the path
	 *  is not empty, else by its legacy MemberGuid and FunctionName; either way by guid, or by name when
	 *  the guid is not valid. Empty for other Blueprints. */
	TArray<FString> GetDesignerBindingsOf(const UBlueprint& Blueprint, const UEdGraph& Graph);

	// Whether Level is the editor world's persistent level or one of its loaded streaming levels.
	bool IsLevelOpenInEditor(const ULevel* Level);

	namespace Private
	{
		// While in scope, IsLevelOpenInEditor also treats Level as open.
		class FScopedOpenLevelOverride
		{
		public:
			explicit FScopedOpenLevelOverride(const ULevel* Level);
			~FScopedOpenLevelOverride();

			FScopedOpenLevelOverride(const FScopedOpenLevelOverride&) = delete;
			FScopedOpenLevelOverride& operator=(const FScopedOpenLevelOverride&) = delete;

		private:
			const ULevel* PreviousLevel = nullptr;
		};
	}
}
