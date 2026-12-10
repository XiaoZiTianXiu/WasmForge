// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "BlueprintDslSupport.h"

#include "Algo/AnyOf.h"
#include "Animation/WidgetAnimation.h"
#include "Blueprint/WidgetTree.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "Engine/Blueprint.h"
#include "Engine/Level.h"
#include "Engine/LevelScriptBlueprint.h"
#include "Engine/LevelStreaming.h"
#include "Engine/World.h"
#include "GraphDsl/DslNames.h"
#include "Misc/Guid.h"
#include "UObject/Class.h"
#include "UObject/TopLevelAssetPath.h"
#include "UObject/UObjectGlobals.h"
#include "WidgetBlueprint.h"

namespace UE::BlueprintDsl
{
	namespace
	{
		struct FServedClass
		{
			const TCHAR* PackageName;
			const TCHAR* ClassName;
			const TCHAR* DisplayName;
			bool bWithSubclasses;
		};

		/** Looked up by path, so the allowlist needs no dependency on the modules that define them.
		 *  Widget Blueprints include Editor Utility Widget Blueprints; their designer data is refused
		 *  separately (see IsWidgetDesignerName). */
		constexpr FServedClass ServedSubclasses[] =
		{
			{ TEXT("/Script/Blutility"), TEXT("EditorUtilityBlueprint"), TEXT("Editor Utility Blueprint"), /*bWithSubclasses*/ true },
			{ TEXT("/Script/UMGEditor"), TEXT("WidgetBlueprint"), TEXT("Widget Blueprint"), /*bWithSubclasses*/ true },
			{ TEXT("/Script/GameplayAbilities"), TEXT("GameplayAbilityBlueprint"), TEXT("Gameplay Ability Blueprint"), /*bWithSubclasses*/ false },
			{ TEXT("/Script/InterchangeEngine"), TEXT("InterchangeBlueprintPipelineBase"), TEXT("Interchange Blueprint Pipeline"), /*bWithSubclasses*/ false },
			{ TEXT("/Script/InterchangeEditorPipelines"), TEXT("InterchangeEditorBlueprintPipelineBase"), TEXT("Interchange Editor Blueprint Pipeline"), /*bWithSubclasses*/ false },
			{ TEXT("/Script/ActorModifierCoreBlueprint"), TEXT("ActorModifierCoreBlueprint"), TEXT("Actor Modifier Blueprint"), /*bWithSubclasses*/ false },
			{ TEXT("/Script/SceneStateBlueprint"), TEXT("SceneStateTaskBlueprint"), TEXT("Scene State Task Blueprint"), /*bWithSubclasses*/ false },
			{ TEXT("/Script/VCamCoreEditor"), TEXT("EditorOnlyVCamModifierBlueprint"), TEXT("Editor-Only VCam Modifier Blueprint"), /*bWithSubclasses*/ false },
			{ TEXT("/Script/DisplayCluster"), TEXT("DisplayClusterBlueprint"), TEXT("nDisplay Blueprint"), /*bWithSubclasses*/ false },
			{ TEXT("/Script/ModelViewViewModelBlueprint"), TEXT("MVVMViewModelBlueprint"), TEXT("Viewmodel Blueprint"), /*bWithSubclasses*/ false },
			{ TEXT("/Script/AvalancheSequence"), TEXT("AvaSequenceDirectorBlueprint"), TEXT("Motion Design Sequence Director Blueprint"), /*bWithSubclasses*/ false },
			{ TEXT("/Script/LevelSequence"), TEXT("LegacyLevelSequenceDirectorBlueprint"), TEXT("Level Sequence Director Blueprint"), /*bWithSubclasses*/ false },
			// Only its K2 graphs are served: the animation graph has a schema of its own, and the animation dialect reads it.
			{ TEXT("/Script/Engine"), TEXT("AnimBlueprint"), TEXT("Animation Blueprint"), /*bWithSubclasses*/ false },
		};

		struct FRefusedClass
		{
			const TCHAR* PackageName;
			const TCHAR* ClassName;
			const TCHAR* Reason;
		};

		constexpr const TCHAR* ControlRigReason = TEXT("Control Rig assets are RigVM graphs, not Blueprint script graphs, and the Blueprint Graph DSL doesn't support them; edit them in the Control Rig editor.");
		constexpr const TCHAR* RigVMReason = TEXT("RigVM assets are RigVM graphs, not Blueprint script graphs, and the Blueprint Graph DSL doesn't support them; edit them in their RigVM editor.");

		/** Matched with subclasses, in order, so Control Rig precedes the RigVM classes it derives from.
		 *  Looked up by path, as the allowlist is. */
		constexpr FRefusedClass RefusedClasses[] =
		{
			{ TEXT("/Script/ControlRigDeveloper"), TEXT("ControlRigBlueprint"), ControlRigReason },
			{ TEXT("/Script/ControlRigDeveloper"), TEXT("ControlRigEditorAsset"), ControlRigReason },
			{ TEXT("/Script/RigVMDeveloper"), TEXT("RigVMBlueprint"), RigVMReason },
			{ TEXT("/Script/RigVMDeveloper"), TEXT("RigVMEditorAsset"), RigVMReason },
			{ TEXT("/Script/ScriptPlugin"), TEXT("ScriptBlueprint"), TEXT("Script Blueprints are compiled from script source files, not graphs, and the Blueprint Graph DSL doesn't support them; edit the script source instead.") },
			{ TEXT("/Script/SceneStateBlueprint"), TEXT("SceneStateBlueprint"), TEXT("Scene State Blueprints are built from state machine graphs, which have no Graph DSL representation; edit them in the Scene State editor.") },
			{ TEXT("/Script/VerseAssetsEditor"), TEXT("PropertyInterfaceBlueprint"), TEXT("Property Interface Blueprints hold only properties and have no script graphs; edit them in the Property Interface editor.") },
		};

		struct FServedSchema
		{
			const TCHAR* PackageName;
			const TCHAR* ClassName;
		};

		/** K2 schema subclasses that served Blueprint classes give their pages; matched exactly, so
		 *  further subclasses such as MVVM conversion-function schemas stay unserved. */
		constexpr FServedSchema ServedSubclassSchemas[] =
		{
			{ TEXT("/Script/GameplayAbilitiesEditor"), TEXT("GameplayAbilityGraphSchema") },
			{ TEXT("/Script/UMGEditor"), TEXT("WidgetGraphSchema") },
		};

		// Compared by address only, never dereferenced.
		const ULevel* OpenLevelOverride = nullptr;

		UClass* Resolve(const FServedClass& Served)
		{
			return FindObject<UClass>(FTopLevelAssetPath(Served.PackageName, Served.ClassName));
		}

		UClass* Resolve(const FServedSchema& Served)
		{
			return FindObject<UClass>(FTopLevelAssetPath(Served.PackageName, Served.ClassName));
		}

		void AppendGraphs(TArray<UEdGraph*>& OutGraphs, const TArray<TObjectPtr<UEdGraph>>& Graphs)
		{
			for (UEdGraph* Graph : Graphs)
			{
				if (Graph)
				{
					OutGraphs.Add(Graph);
				}
			}
		}
	}

	bool IsServedBlueprintClass(const UClass* BlueprintClass)
	{
		if (!BlueprintClass)
		{
			return false;
		}
		if (BlueprintClass == UBlueprint::StaticClass() || BlueprintClass == ULevelScriptBlueprint::StaticClass())
		{
			return true;
		}
		for (const FServedClass& Served : ServedSubclasses)
		{
			const UClass* Root = Resolve(Served);
			if (Root && (Served.bWithSubclasses ? BlueprintClass->IsChildOf(Root) : BlueprintClass == Root))
			{
				return true;
			}
		}
		return false;
	}

	TArray<UClass*> GetServedBlueprintClasses()
	{
		TArray<UClass*> Classes = { UBlueprint::StaticClass(), ULevelScriptBlueprint::StaticClass() };
		for (const FServedClass& Served : ServedSubclasses)
		{
			if (UClass* Root = Resolve(Served))
			{
				Classes.Add(Root);
			}
		}
		return Classes;
	}

	TArray<FString> GetServedBlueprintClassDisplayNames()
	{
		TArray<FString> Names = { TEXT("Level Blueprint") };
		for (const FServedClass& Served : ServedSubclasses)
		{
			if (Resolve(Served))
			{
				Names.Add(Served.DisplayName);
			}
		}
		Names.Sort();
		Names.Insert(TEXT("Blueprint"), 0);
		return Names;
	}

	FString GetAssetClassRefusalReason(const UClass* AssetClass)
	{
		if (!AssetClass)
		{
			return FString();
		}
		for (const FRefusedClass& Refused : RefusedClasses)
		{
			const UClass* Root = FindObject<UClass>(FTopLevelAssetPath(Refused.PackageName, Refused.ClassName));
			if (Root && AssetClass->IsChildOf(Root))
			{
				return Refused.Reason;
			}
		}
		return FString();
	}

	TArray<UEdGraph*> GetTopLevelGraphs(const UBlueprint& Blueprint)
	{
		TArray<UEdGraph*> Graphs;
		AppendGraphs(Graphs, Blueprint.UbergraphPages);
		AppendGraphs(Graphs, Blueprint.FunctionGraphs);
		for (const FBPInterfaceDescription& Interface : Blueprint.ImplementedInterfaces)
		{
			AppendGraphs(Graphs, Interface.Graphs);
		}
		return Graphs;
	}

	bool HasServedGraphSchema(const UEdGraph& Graph)
	{
		const UClass* Schema = Graph.Schema.Get();
		return Schema && (Schema == UEdGraphSchema_K2::StaticClass()
			|| Algo::AnyOf(ServedSubclassSchemas, [Schema](const FServedSchema& Served) { return Schema == Resolve(Served); }));
	}

	bool IsServedGraph(const UBlueprint& Blueprint, const UEdGraph& Graph)
	{
		return HasServedGraphSchema(Graph) && GetTopLevelGraphs(Blueprint).Contains(&Graph);
	}

	bool IsWidgetDesignerName(const UBlueprint& Blueprint, const FString& Name)
	{
		const UWidgetBlueprint* WidgetBlueprint = Cast<UWidgetBlueprint>(&Blueprint);
		if (!WidgetBlueprint || Name.IsEmpty())
		{
			return false;
		}
		if (Name.Equals(WidgetTreeName, ESearchCase::IgnoreCase))
		{
			return true;
		}
		// FName comparison is case-insensitive, as scope segments are. A name no FName holds names no member,
		// and finding rather than adding keeps a name too long for an FName from being fatal.
		const FName MemberName = UE::GraphDsl::Names::FindExistingName(Name);
		if (MemberName.IsNone())
		{
			return false;
		}
		if (WidgetBlueprint->WidgetTree && WidgetBlueprint->WidgetTree->FindWidget(MemberName))
		{
			return true;
		}
		return Algo::AnyOf(WidgetBlueprint->Animations, [&MemberName](const UWidgetAnimation* Animation)
		{
			return Animation && Animation->GetFName() == MemberName;
		});
	}

	TArray<FString> GetDesignerBindingsOf(const UBlueprint& Blueprint, const UEdGraph& Graph)
	{
		TArray<FString> Bindings;
		const UWidgetBlueprint* WidgetBlueprint = Cast<UWidgetBlueprint>(&Blueprint);
		if (!WidgetBlueprint)
		{
			return Bindings;
		}
		for (const FDelegateEditorBinding& Binding : WidgetBlueprint->Bindings)
		{
			// UMG resolves a binding from its SourcePath's last segment when it has one; the legacy fields can be stale.
			FGuid BoundGuid = Binding.MemberGuid;
			FName BoundName = Binding.FunctionName;
			if (!Binding.SourcePath.IsEmpty())
			{
				const FEditorPropertyPathSegment& LastSegment = Binding.SourcePath.Segments.Last();
				BoundGuid = LastSegment.GetMemberGuid();
				BoundName = LastSegment.GetMemberName();
			}
			const bool bNamesGraph = BoundGuid.IsValid()
				? BoundGuid == Graph.GraphGuid
				: BoundName == Graph.GetFName();
			if (Binding.Kind == EBindingKind::Function && bNamesGraph)
			{
				Bindings.Add(FString::Printf(TEXT("%s.%s"), *Binding.ObjectName, *Binding.PropertyName.ToString()));
			}
		}
		return Bindings;
	}

	bool IsLevelOpenInEditor(const ULevel* Level)
	{
		if (!Level)
		{
			return false;
		}
		if (Level == OpenLevelOverride)
		{
			return true;
		}
		const UWorld* EditorWorld = GEditor ? GEditor->GetEditorWorldContext().World() : nullptr;
		if (!EditorWorld)
		{
			return false;
		}
		if (Level == EditorWorld->PersistentLevel)
		{
			return true;
		}
		for (const ULevelStreaming* StreamingLevel : EditorWorld->GetStreamingLevels())
		{
			if (StreamingLevel && StreamingLevel->GetLoadedLevel() == Level)
			{
				return true;
			}
		}
		return false;
	}

	namespace Private
	{
		FScopedOpenLevelOverride::FScopedOpenLevelOverride(const ULevel* Level)
			: PreviousLevel(OpenLevelOverride)
		{
			OpenLevelOverride = Level;
		}

		FScopedOpenLevelOverride::~FScopedOpenLevelOverride()
		{
			OpenLevelOverride = PreviousLevel;
		}
	}
}
