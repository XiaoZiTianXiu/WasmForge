// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AnimGenOfflineRegistry.h"
#include "AnimGenOfflineLog.h"
#include "AnimGenOfflinePoseGenerator.h"
#include "AnimGenOfflinePoseGeneratorEditor.h"
#include "UObject/UnrealType.h"
#include "UObject/Class.h"
#include "UObject/Package.h"

namespace UE::AnimGenOffline
{
	namespace GlobalSettingIds
	{
		const FName DrawFootContacts("AnimGenOffline.DrawFootContacts");
		const FName DrawTargetPoses("AnimGenOffline.DrawTargetPoses");
		const FName DrawTargetTransforms("AnimGenOffline.DrawTargetTransforms");
		const FName DrawGeneratedTrajectory("AnimGenOffline.DrawGeneratedTrajectory");
		const FName DrawAllSections("AnimGenOffline.DrawAllSections");
	}

	void FAnimGenOfflineRegistry::AddReferencedObjects(FReferenceCollector& Collector)
	{
		for (TPair<FName, FAnimGenOfflineGlobalSetting>& SettingPair : GlobalSettingsById)
		{
			Collector.AddReferencedObject(SettingPair.Value.SettingsObject);
		}
	}

	bool FAnimGenOfflineRegistry::HasPoseGeneratorFactory(const UClass* PoseGeneratorClass) const
	{
		while (PoseGeneratorClass && PoseGeneratorClass != UObject::StaticClass())
		{
			if (PoseGeneratorClassToFactory.Contains(PoseGeneratorClass))
			{
				return true;
			}
			PoseGeneratorClass = PoseGeneratorClass->GetSuperClass();
		}
		return false;
	}

	bool FAnimGenOfflineRegistry::IsPoseGeneratorModule(FName ScriptPackageName) const
	{
		for (const TPair<UClass*, FMakePoseGeneratorEditor>& Factory : PoseGeneratorClassToFactory)
		{
			const UClass* GeneratorClass = Factory.Key;
			if (GeneratorClass && GeneratorClass->GetOutermost()->GetFName() == ScriptPackageName)
			{
				return true;
			}
		}
		return false;
	}

	FString FAnimGenOfflineRegistry::GetReferencerName() const
	{
		return TEXT("FAnimGenOfflineRegistry");
	}

	UAnimGenOfflinePoseGeneratorEditor* FAnimGenOfflineRegistry::FindPoseGeneratorEditor(UAnimGenOfflinePoseGenerator* PoseGenerator)
	{
		if (!PoseGenerator)
		{
			return nullptr;
		}

		return Cast<UAnimGenOfflinePoseGeneratorEditor>(PoseGenerator->EditorInstance.Get());
	}

	UAnimGenOfflinePoseGeneratorEditor* FAnimGenOfflineRegistry::GetOrCreatePoseGeneratorEditor(UAnimGenOfflinePoseGenerator* PoseGenerator)
	{
		if (!PoseGenerator)
		{
			return nullptr;
		}

		if (UAnimGenOfflinePoseGeneratorEditor* ExistingEditor = FindPoseGeneratorEditor(PoseGenerator))
		{
			return ExistingEditor;
		}

		// Find the factory function for this class.
		// Walk up the class hierarchy to find a registered factory.
		const UClass* CurrentClass = PoseGenerator->GetClass();
		while (CurrentClass && CurrentClass != UObject::StaticClass())
		{
			if (const FMakePoseGeneratorEditor* FactoryFunction = PoseGeneratorClassToFactory.Find(CurrentClass))
			{
				// Create a new editor instance.
				UAnimGenOfflinePoseGeneratorEditor* NewEditor = (*FactoryFunction)(PoseGenerator->GetOuter());
				if (NewEditor)
				{
					NewEditor->SetPoseGenerator(PoseGenerator);
					PoseGenerator->EditorInstance = NewEditor;
					NewEditor->Init();
					return NewEditor;
				}
			}
			CurrentClass = CurrentClass->GetSuperClass();
		}

		return nullptr;
	}

	void FAnimGenOfflineRegistry::RegisterPoseGenerator(TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass,
	                                                    FMakePoseGeneratorEditor MakeEditorFunction)
	{
		if (PoseGeneratorClass && MakeEditorFunction)
		{
			PoseGeneratorClassToFactory.Add(PoseGeneratorClass.Get(), MoveTemp(MakeEditorFunction));
		}
	}

	void FAnimGenOfflineRegistry::UnregisterPoseGenerator(UClass* PoseGeneratorClass)
	{
		// Pointer-only Remove that never dereferences the class, so it is safe even after the UClass has been freed.
		if (PoseGeneratorClass != nullptr)
		{
			PoseGeneratorClassToFactory.Remove(PoseGeneratorClass);
		}
	}

	void FAnimGenOfflineRegistry::RegisterPoseGeneratorScriptingInfo(TSubclassOf<UAnimGenOfflinePoseGenerator> PoseGeneratorClass,
	                                                                 FAnimGenOfflinePoseGeneratorScriptingInfo ScriptingInfo)
	{
		// Every generator class finds the info of its nearest superclass, so info on the base class would speak for all of them.
		UClass* GeneratorClass = PoseGeneratorClass.Get();
		if (!GeneratorClass || GeneratorClass == UAnimGenOfflinePoseGenerator::StaticClass())
		{
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"Scripting info was not registered. It needs a pose generator class of its own, and got {Class}.",
				GeneratorClass ? GeneratorClass->GetName() : FString(TEXT("no class")));
			return;
		}
		PoseGeneratorClassToScriptingInfo.Add(GeneratorClass, MoveTemp(ScriptingInfo));
	}

	void FAnimGenOfflineRegistry::UnregisterPoseGeneratorScriptingInfo(UClass* PoseGeneratorClass)
	{
		if (PoseGeneratorClass != nullptr)
		{
			PoseGeneratorClassToScriptingInfo.Remove(PoseGeneratorClass);
		}
	}

	const FAnimGenOfflinePoseGeneratorScriptingInfo* FAnimGenOfflineRegistry::FindPoseGeneratorScriptingInfo(const UClass* PoseGeneratorClass) const
	{
		while (PoseGeneratorClass && PoseGeneratorClass != UObject::StaticClass())
		{
			if (const FAnimGenOfflinePoseGeneratorScriptingInfo* ScriptingInfo = PoseGeneratorClassToScriptingInfo.Find(PoseGeneratorClass))
			{
				return ScriptingInfo;
			}
			PoseGeneratorClass = PoseGeneratorClass->GetSuperClass();
		}
		return nullptr;
	}

	TConstArrayView<FAnimGenOfflineRetargetChainPatch> FAnimGenOfflineRegistry::FindRetargetChainPatches(const FSoftObjectPath& SkeletalMeshPath) const
	{
		if (SkeletalMeshPath.IsNull())
		{
			return {};
		}
		for (const TPair<UClass*, FMakePoseGeneratorEditor>& Registration : PoseGeneratorClassToFactory)
		{
			const UClass* GeneratorClass = Registration.Key;
			if (!GeneratorClass)
			{
				continue;
			}
			const UAnimGenOfflinePoseGenerator* Generator = GeneratorClass->GetDefaultObject<UAnimGenOfflinePoseGenerator>();
			if (Generator && Generator->GetGenerationSkeletalMeshPath() == SkeletalMeshPath)
			{
				return Generator->GetRetargetChainPatches();
			}
		}
		return {};
	}

	void FAnimGenOfflineRegistry::RemovePoseGeneratorEditorInstance(UAnimGenOfflinePoseGenerator* PoseGenerator)
	{
		if (PoseGenerator)
		{
			PoseGenerator->EditorInstance = nullptr;
		}
	}

	void FAnimGenOfflineRegistry::RegisterGlobalSetting(FName SettingId, UObject* SettingsObject, FName PropertyName)
	{
		if (SettingId.IsNone() || !SettingsObject || PropertyName.IsNone())
		{
			return;
		}

		// First registration wins, so plugins sharing one setting ID all resolve to the same stored value.
		if (GlobalSettingsById.Contains(SettingId))
		{
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"Global setting {SettingId} is already registered, keeping the first registration.", SettingId);
			return;
		}

		if (!SettingsObject->GetClass()->FindPropertyByName(PropertyName))
		{
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"Global setting {SettingId} names property {PropertyName} which {Class} does not have, skipping the registration.",
				SettingId, PropertyName, SettingsObject->GetClass()->GetName());
			return;
		}

		FAnimGenOfflineGlobalSetting Setting;
		Setting.SettingId = SettingId;
		Setting.SettingsObject = SettingsObject;
		Setting.PropertyName = PropertyName;
		GlobalSettingsById.Add(SettingId, MoveTemp(Setting));
	}

	void FAnimGenOfflineRegistry::UnregisterGlobalSetting(FName SettingId)
	{
		GlobalSettingsById.Remove(SettingId);
	}

	const FAnimGenOfflineGlobalSetting* FAnimGenOfflineRegistry::FindGlobalSetting(FName SettingId) const
	{
		return GlobalSettingsById.Find(SettingId);
	}

	void FAnimGenOfflineRegistry::GetGlobalSettingIds(TArray<FName>& OutSettingIds) const
	{
		OutSettingIds.Reset(GlobalSettingsById.Num());
		GlobalSettingsById.GenerateKeyArray(OutSettingIds);
		OutSettingIds.Sort(FNameLexicalLess());
	}

	FProperty* FAnimGenOfflineRegistry::ResolveGlobalSettingProperty(FName SettingId, UObject*& OutSettingsObject) const
	{
		OutSettingsObject = nullptr;

		const FAnimGenOfflineGlobalSetting* Setting = FindGlobalSetting(SettingId);
		if (!Setting || !Setting->SettingsObject)
		{
			return nullptr;
		}

		FProperty* Property = Setting->SettingsObject->GetClass()->FindPropertyByName(Setting->PropertyName);
		if (Property)
		{
			OutSettingsObject = Setting->SettingsObject;
		}
		return Property;
	}

	bool FAnimGenOfflineRegistry::GetGlobalSettingBool(FName SettingId, bool bDefaultValue) const
	{
		UObject* SettingsObject = nullptr;
		const FBoolProperty* BoolProperty = CastField<FBoolProperty>(ResolveGlobalSettingProperty(SettingId, SettingsObject));
		if (!BoolProperty || !SettingsObject)
		{
			return bDefaultValue;
		}

		return BoolProperty->GetPropertyValue(BoolProperty->ContainerPtrToValuePtr<void>(SettingsObject));
	}

	void FAnimGenOfflineRegistry::SetGlobalSettingBool(FName SettingId, bool bValue)
	{
		UObject* SettingsObject = nullptr;
		const FBoolProperty* BoolProperty = CastField<FBoolProperty>(ResolveGlobalSettingProperty(SettingId, SettingsObject));
		if (!BoolProperty || !SettingsObject)
		{
			return;
		}

		void* ValuePtr = BoolProperty->ContainerPtrToValuePtr<void>(SettingsObject);
		if (BoolProperty->GetPropertyValue(ValuePtr) == bValue)
		{
			return;
		}

		BoolProperty->SetPropertyValue(ValuePtr, bValue);
		SettingsObject->SaveConfig();
	}

	void FAnimGenOfflineRegistry::RegisterPoseGeneratorMenu(
		FName MenuId,
		const FText& DisplayName,
		const FText& Tooltip,
		FPopulatePoseGeneratorMenu PopulateMenu)
	{
		if (MenuId.IsNone() || !PopulateMenu)
		{
			return;
		}

		const bool bAlreadyRegistered = PoseGeneratorMenus.ContainsByPredicate(
			[MenuId](const FAnimGenOfflinePoseGeneratorMenu& Menu)
			{
				return Menu.MenuId == MenuId;
			});
		if (bAlreadyRegistered)
		{
			UE_LOGFMT(LogAnimGenOffline, Warning,
				"Pose generator menu {MenuId} is already registered, keeping the first registration.", MenuId);
			return;
		}

		FAnimGenOfflinePoseGeneratorMenu& NewMenu = PoseGeneratorMenus.AddDefaulted_GetRef();
		NewMenu.MenuId = MenuId;
		NewMenu.DisplayName = DisplayName;
		NewMenu.Tooltip = Tooltip;
		NewMenu.PopulateMenu = MoveTemp(PopulateMenu);

		// Sorted on registration so opening the menu never sorts. The ID orders menus that share a name.
		PoseGeneratorMenus.Sort(
			[](const FAnimGenOfflinePoseGeneratorMenu& Left, const FAnimGenOfflinePoseGeneratorMenu& Right)
			{
				const int32 NameOrder = Left.DisplayName.CompareToCaseIgnored(Right.DisplayName);
				return NameOrder != 0 ? NameOrder < 0 : Left.MenuId.LexicalLess(Right.MenuId);
			});
	}

	void FAnimGenOfflineRegistry::UnregisterPoseGeneratorMenu(FName MenuId)
	{
		PoseGeneratorMenus.RemoveAll(
			[MenuId](const FAnimGenOfflinePoseGeneratorMenu& Menu)
			{
				return Menu.MenuId == MenuId;
			});
	}

	const TArray<FAnimGenOfflinePoseGeneratorMenu>& FAnimGenOfflineRegistry::GetPoseGeneratorMenus() const
	{
		return PoseGeneratorMenus;
	}

	void FAnimGenOfflineRegistry::RegisterDefaultCharacterFavorite(
		const FAnimGenOfflineCharacterFavorite& Favorite,
		const FSoftObjectPath& ThumbnailAssetPath)
	{
		if (Favorite.FavoriteId.IsNone() || Favorite.Name.TrimStartAndEnd().IsEmpty() ||
			!Favorite.Settings.PoseGeneratorClass.IsValid() || FindDefaultCharacterFavorite(Favorite.FavoriteId))
		{
			return;
		}
		DefaultCharacterFavorites.Add(Favorite);
		if (!ThumbnailAssetPath.IsNull() && !ThumbnailAssetPath.GetLongPackageName().StartsWith(TEXT("/Game/")))
		{
			DefaultCharacterFavoriteThumbnails.Add(Favorite.FavoriteId, ThumbnailAssetPath);
		}
	}

	void FAnimGenOfflineRegistry::UnregisterDefaultCharacterFavorite(FName FavoriteId)
	{
		DefaultCharacterFavorites.RemoveAll([FavoriteId](const FAnimGenOfflineCharacterFavorite& Favorite)
			{
				return Favorite.FavoriteId == FavoriteId;
			});
		DefaultCharacterFavoriteThumbnails.Remove(FavoriteId);
	}

	const FAnimGenOfflineCharacterFavorite* FAnimGenOfflineRegistry::FindDefaultCharacterFavorite(FName FavoriteId) const
	{
		return DefaultCharacterFavorites.FindByPredicate([FavoriteId](const FAnimGenOfflineCharacterFavorite& Favorite)
			{
				return Favorite.FavoriteId == FavoriteId;
			});
	}

	const TArray<FAnimGenOfflineCharacterFavorite>& FAnimGenOfflineRegistry::GetDefaultCharacterFavorites() const
	{
		return DefaultCharacterFavorites;
	}

	FSoftObjectPath FAnimGenOfflineRegistry::GetDefaultCharacterFavoriteThumbnail(FName FavoriteId) const
	{
		const FSoftObjectPath* ThumbnailAssetPath = DefaultCharacterFavoriteThumbnails.Find(FavoriteId);
		return ThumbnailAssetPath ? *ThumbnailAssetPath : FSoftObjectPath();
	}
} // namespace UE::AnimGenOffline
