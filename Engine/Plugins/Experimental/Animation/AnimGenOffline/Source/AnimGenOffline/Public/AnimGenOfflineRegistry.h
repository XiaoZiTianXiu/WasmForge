// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Containers/ArrayView.h"
#include "AnimGenOfflineCharacterFavorite.h"
#include "Misc/Optional.h"
#include "Templates/SubclassOf.h"
#include "UObject/GCObject.h"

#define UE_API ANIMGENOFFLINE_API

class UAnimGenOfflinePoseGenerator;
class UAnimGenOfflinePoseGeneratorEditor;
class FProperty;
class UToolMenu;
struct FAnimGenOfflineRetargetChainPatch;

namespace UE::AnimGenOffline
{
	/** Function signature for creating a pose generator editor instance. */
	using FMakePoseGeneratorEditor = TFunction<UAnimGenOfflinePoseGeneratorEditor*(UObject* Outer)>;

	/** Function signature for filling the submenu a generator plugin lists under Pose Generators. */
	using FPopulatePoseGeneratorMenu = TFunction<void(UToolMenu* Menu)>;

	/**
	 * IDs of the shared global settings AnimGenOffline registers itself. Generator editors list them
	 * in GetGlobalSettingIds and any plugin can query them via FAnimGenOfflineModule::GetGlobalSettingBool.
	 */
	namespace GlobalSettingIds
	{
		extern UE_API const FName DrawFootContacts;
		extern UE_API const FName DrawTargetPoses;
		extern UE_API const FName DrawTargetTransforms;
		extern UE_API const FName DrawGeneratedTrajectory;
		extern UE_API const FName DrawAllSections;
	}

	/**
	 * One registered global setting: a config UPROPERTY on a settings object, addressed by a
	 * unique ID so multiple generator plugins can share a single setting and its stored value.
	 */
	struct FAnimGenOfflineGlobalSetting
	{
		FName SettingId;
		TObjectPtr<UObject> SettingsObject;
		FName PropertyName;
	};

	/**
	 * One submenu a generator plugin lists under Pose Generators in the Sequencer toolbar dropdown,
	 * holding that generator's own settings and tools.
	 */
	struct FAnimGenOfflinePoseGeneratorMenu
	{
		FName MenuId;
		FText DisplayName;
		FText Tooltip;
		FPopulatePoseGeneratorMenu PopulateMenu;
	};

	/** What a generator plugin tells scripts and AI agents about its pose generator class. Every member is optional. */
	struct FAnimGenOfflinePoseGeneratorScriptingInfo
	{
		// The registered path of the agent skill class of the plugin, which holds what an agent needs to know about the generator.
		FString AgentSkillPath;

		// The guide document of the plugin, as a path relative to a plugins directory of the engine or of the project, restricted ones included.
		FString AgentGuidePath;

		// The generator property that holds how many variations one generation makes. None when the generator makes one animation.
		FName VariationCountPropertyName;

		// The whole number generator property that holds the random seed, so a script can ask for another take. None when it has no seed.
		FName SeedPropertyName;

		// One line on what the generator does well and what it cannot do, so an agent can choose between generators.
		FString StrengthsSummary;

		// The longest stretch in seconds that one text should drive before the quality degrades, so keyed texts can make a section longer.
		// Zero when the plugin gives no number.
		double RecommendedMaxDurationSeconds = 0.0;

		// Whether the generated motion follows a path the character has in Sequencer, such as a spline or transform keys.
		TOptional<bool> bFollowsPath;

		// Whether the character can keep its facing while it moves sideways or backward along a path.
		TOptional<bool> bCanStrafe;
	};

	/**
	 * Maps runtime UAnimGenOfflinePoseGenerator classes to their editor counterparts.
	 * New generator types register their editor factory via RegisterPoseGenerator at module startup.
	 */
	class FAnimGenOfflineRegistry : public FGCObject
	{
	public:
		//~ Begin FGCObject interface.
		virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
		virtual FString GetReferencerName() const override;
		//~ End FGCObject interface.

		UE_API UAnimGenOfflinePoseGeneratorEditor* FindPoseGeneratorEditor(UAnimGenOfflinePoseGenerator* PoseGenerator);

		/**
		 * Get or create the editor object for a pose generator instance, reusing an existing one if present.
		 * Returns nullptr if no factory is registered for the class.
		 */
		UE_API UAnimGenOfflinePoseGeneratorEditor* GetOrCreatePoseGeneratorEditor(UAnimGenOfflinePoseGenerator* PoseGenerator);

		/** Register a factory function that creates editor objects for a pose generator class. */
		UE_API void RegisterPoseGenerator(TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass, FMakePoseGeneratorEditor MakeEditorFunction);

		/**
		 * Unregister the factory function for a pose generator class.
		 * Takes UClass* so the call is safe even if the UClass has been freed (e.g. during engine exit).
		 */
		UE_API void UnregisterPoseGenerator(UClass* PoseGeneratorClass);

		/** Whether the generator class or a superclass has a registered editor factory. */
		UE_API bool HasPoseGeneratorFactory(const UClass* PoseGeneratorClass) const;

		/** Whether the script package contains a currently registered generator class. */
		UE_API bool IsPoseGeneratorModule(FName ScriptPackageName) const;

		/** Reuse a registered generator's skeleton corrections when its mesh is another generator's character. */
		UE_API TConstArrayView<FAnimGenOfflineRetargetChainPatch> FindRetargetChainPatches(const FSoftObjectPath& SkeletalMeshPath) const;

		/** Register what scripts and AI agents are told about a concrete pose generator class and the classes derived from it. A second
		 * registration for a class replaces the first. A null class and the abstract base class are refused with a log line. */
		UE_API void RegisterPoseGeneratorScriptingInfo(TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass,
			FAnimGenOfflinePoseGeneratorScriptingInfo ScriptingInfo);

		/** Remove the scripting info of a class. Takes UClass* and never dereferences it, so it is safe after the class was freed. */
		UE_API void UnregisterPoseGeneratorScriptingInfo(UClass* PoseGeneratorClass);

		/** The scripting info registered for the generator class, or else for its nearest superclass, since the lookup walks up the
		 * super classes. Null when none of them has any. */
		UE_API const FAnimGenOfflinePoseGeneratorScriptingInfo* FindPoseGeneratorScriptingInfo(const UClass* PoseGeneratorClass) const;

		/** Releases the generator's cached editor so the next lookup can create a fresh instance. */
		UE_API void RemovePoseGeneratorEditorInstance(UAnimGenOfflinePoseGenerator* PoseGenerator);

		/**
		 * Register a global setting shown in the Sequencer toolbar dropdown while a generator lists its ID. Any config
		 * UPROPERTY works (bools render as an On/Off toggle). A duplicate ID keeps the first registration.
		 */
		UE_API void RegisterGlobalSetting(FName SettingId, UObject* SettingsObject, FName PropertyName);

		/** Remove a registered global setting when its owning module shuts down. */
		UE_API void UnregisterGlobalSetting(FName SettingId);

		/** Find a registered global setting by ID, or null when unknown. */
		UE_API const FAnimGenOfflineGlobalSetting* FindGlobalSetting(FName SettingId) const;

		/** The IDs of every registered global setting, sorted by name so listings stay stable. */
		UE_API void GetGlobalSettingIds(TArray<FName>& OutSettingIds) const;

		/** Resolve the setting's property and owning object, or null when unregistered or stale. */
		UE_API FProperty* ResolveGlobalSettingProperty(FName SettingId, UObject*& OutSettingsObject) const;

		/** The value of a registered bool global setting, or DefaultValue when it cannot be resolved. */
		UE_API bool GetGlobalSettingBool(FName SettingId, bool bDefaultValue) const;

		/** Set a bool global setting and save it to the owning object's config. No-op when unchanged. */
		UE_API void SetGlobalSettingBool(FName SettingId, bool bValue);

		/**
		 * Register a submenu listed under Pose Generators in the Sequencer toolbar dropdown, sorted by DisplayName.
		 * PopulateMenu runs each time the submenu opens. A duplicate ID keeps the first registration.
		 */
		UE_API void RegisterPoseGeneratorMenu(
			FName MenuId,
			const FText& DisplayName,
			const FText& Tooltip,
			FPopulatePoseGeneratorMenu PopulateMenu);

		/** Remove a registered pose generator menu when its owning module shuts down. */
		UE_API void UnregisterPoseGeneratorMenu(FName MenuId);

		/** The registered pose generator menus in the order they are listed, sorted by display name. */
		UE_API const TArray<FAnimGenOfflinePoseGeneratorMenu>& GetPoseGeneratorMenus() const;

		// Register at plugin startup with a namespaced stable ID. The optional thumbnail must live
		// outside /Game. Dedicated images should use UAnimGenOfflineCharacterFavoriteThumbnailAsset.
		UE_API void RegisterDefaultCharacterFavorite(
			const FAnimGenOfflineCharacterFavorite& Favorite,
			const FSoftObjectPath& ThumbnailAssetPath = FSoftObjectPath());
		UE_API void UnregisterDefaultCharacterFavorite(FName FavoriteId);
		UE_API const FAnimGenOfflineCharacterFavorite* FindDefaultCharacterFavorite(FName FavoriteId) const;
		UE_API const TArray<FAnimGenOfflineCharacterFavorite>& GetDefaultCharacterFavorites() const;
		UE_API FSoftObjectPath GetDefaultCharacterFavoriteThumbnail(FName FavoriteId) const;

	private:
		TArray<FAnimGenOfflineCharacterFavorite> DefaultCharacterFavorites;
		TMap<FName, FSoftObjectPath> DefaultCharacterFavoriteThumbnails;

		/** Map from pose generator class to factory function. */
		TMap<UClass*, FMakePoseGeneratorEditor> PoseGeneratorClassToFactory;

		/** Map from pose generator class to what scripts are told about it. */
		TMap<UClass*, FAnimGenOfflinePoseGeneratorScriptingInfo> PoseGeneratorClassToScriptingInfo;

		/** Map from global setting ID to its backing property registration. */
		TMap<FName, FAnimGenOfflineGlobalSetting> GlobalSettingsById;

		/** The registered pose generator menus, kept sorted by display name. */
		TArray<FAnimGenOfflinePoseGeneratorMenu> PoseGeneratorMenus;
	};
} // namespace UE::AnimGenOffline

#undef UE_API
