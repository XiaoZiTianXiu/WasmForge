// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "SoundCueTemplateEditorSubsystem.h"

#include "AssetToolsModule.h"
#include "AudioEditorScriptingUtils.h"
#include "Misc/NamePermissionList.h"
#include "Sound/SoundNode.h"
#include "SoundCueContainer.h"
#include "SoundCueTemplate.h"
#include "SoundCueTemplateFactory.h"
#include "SoundCueTemplateSettings.h"
#include "UObject/UObjectIterator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(SoundCueTemplateEditorSubsystem)

namespace UE::Audio::SoundCueTemplateEditorSubsystem::Private
{
	// Matches the class picker filter in USoundCueTemplateFactory::ConfigureProperties.
	bool IsCreatableTemplateClass(const UClass* TemplateClass)
	{
		return TemplateClass
			&& TemplateClass->IsChildOf(USoundCueTemplate::StaticClass())
			&& !TemplateClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists | CLASS_HideDropDown);
	}

	bool IsCreateAllowed(const UClass* TemplateClass)
	{
		const TSharedRef<FPathPermissionList>& CreatePermissions = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get().GetAssetClassPathPermissionList(EAssetClassAction::CreateAsset);
		return !CreatePermissions->HasFiltering() || CreatePermissions->PassesFilter(TemplateClass->GetClassPathName().ToString());
	}
}

TArray<UClass*> USoundCueTemplateEditorSubsystem::GetSoundCueTemplateClasses()
{
	using namespace UE::Audio::SoundCueTemplateEditorSubsystem::Private;

	TArray<UClass*> DerivedClasses;
	GetDerivedClasses(USoundCueTemplate::StaticClass(), DerivedClasses, true);

	TArray<UClass*> TemplateClasses = DerivedClasses.FilterByPredicate([](const UClass* TemplateClass) { return IsCreatableTemplateClass(TemplateClass) && IsCreateAllowed(TemplateClass); });
	TemplateClasses.Sort([](const UClass& A, const UClass& B) { return A.GetName() < B.GetName(); });
	return TemplateClasses;
}

USoundCueTemplate* USoundCueTemplateEditorSubsystem::CreateSoundCueTemplate(const FString& PackagePath, const FString& AssetName, TSubclassOf<USoundCueTemplate> TemplateClass)
{
	using namespace UE::Audio::EditorScripting;
	using namespace UE::Audio::SoundCueTemplateEditorSubsystem::Private;

	if (!IsCreatableTemplateClass(TemplateClass))
	{
		RaiseError(TEXT("CreateSoundCueTemplate"), FString::Printf(TEXT("'%s' is not a creatable Sound Cue Template class (see GetSoundCueTemplateClasses)"), *GetNameSafe(TemplateClass)));
		return nullptr;
	}

	FString InternalPackagePath;
	if (!CheckCanCreateAssetClass(TEXT("CreateSoundCueTemplate"), TemplateClass) || !CheckCanCreateAsset(TEXT("CreateSoundCueTemplate"), PackagePath, AssetName, InternalPackagePath))
	{
		return nullptr;
	}

	USoundCueTemplateFactory* Factory = NewObject<USoundCueTemplateFactory>();
	Factory->SoundCueTemplateClass = TemplateClass;

	IAssetTools& AssetTools = FModuleManager::LoadModuleChecked<FAssetToolsModule>("AssetTools").Get();
	USoundCueTemplate* Template = Cast<USoundCueTemplate>(AssetTools.CreateAsset(AssetName, InternalPackagePath, TemplateClass, Factory));
	if (!Template)
	{
		RaiseError(TEXT("CreateSoundCueTemplate"), FString::Printf(TEXT("failed to create a %s at '%s'"), *TemplateClass->GetName(), *ToDisplayPath(InternalPackagePath / AssetName)));
	}
	return Template;
}

TArray<FSoundCueTemplateQualitySettings> USoundCueTemplateEditorSubsystem::GetTemplateQualitySettings() const
{
	return GetDefault<USoundCueTemplateSettings>()->QualityLevels;
}

void USoundCueTemplateEditorSubsystem::SetTemplateQualitySettings(int32 QualityLevel, int32 MaxConcatenatedVariations, int32 MaxRandomizedVariations, int32 MaxMixVariations)
{
	using namespace UE::Audio::EditorScripting;

	USoundCueTemplateSettings* Settings = GetMutableDefault<USoundCueTemplateSettings>();
	if (!Settings->QualityLevels.IsValidIndex(QualityLevel))
	{
		RaiseError(TEXT("SetTemplateQualitySettings"), FString::Printf(TEXT("quality level %d is out of range; there are %d"), QualityLevel, Settings->QualityLevels.Num()));
		return;
	}
	if (FMath::Min3(MaxConcatenatedVariations, MaxRandomizedVariations, MaxMixVariations) < 1)
	{
		RaiseError(TEXT("SetTemplateQualitySettings"), TEXT("variation limits must be at least 1"));
		return;
	}
	// A Container rebuild gives its node one child per variation, and a sound node holds at most this many.
	if (FMath::Max3(MaxConcatenatedVariations, MaxRandomizedVariations, MaxMixVariations) > USoundNode::MAX_ALLOWED_CHILD_NODES)
	{
		RaiseError(TEXT("SetTemplateQualitySettings"), FString::Printf(TEXT("variation limits must be at most %d"), USoundNode::MAX_ALLOWED_CHILD_NODES));
		return;
	}

	FSoundCueTemplateQualitySettings& QualitySettings = Settings->QualityLevels[QualityLevel];
	TSet<ESoundContainerType> ChangedTypes;
	auto SetLimit = [&ChangedTypes](int32& Limit, int32 NewLimit, ESoundContainerType ContainerType)
	{
		if (Limit != NewLimit)
		{
			Limit = NewLimit;
			ChangedTypes.Add(ContainerType);
		}
	};
	SetLimit(QualitySettings.MaxConcatenatedVariations, MaxConcatenatedVariations, ESoundContainerType::Concatenate);
	SetLimit(QualitySettings.MaxRandomizedVariations, MaxRandomizedVariations, ESoundContainerType::Randomize);
	SetLimit(QualitySettings.MaxMixVariations, MaxMixVariations, ESoundContainerType::Mix);

	// Rebuilding dirties the Container's package, so only touch the ones whose limit changed.
	for (TObjectIterator<USoundCueContainer> It(RF_ClassDefaultObject | RF_ArchetypeObject); It; ++It)
	{
		if (ChangedTypes.Contains(It->ContainerType))
		{
			It->RebuildGraph(**It);
		}
	}
}

void USoundCueTemplateEditorSubsystem::SaveTemplateQualitySettings()
{
	USoundCueTemplateSettings* Settings = GetMutableDefault<USoundCueTemplateSettings>();
	UE::Audio::EditorScripting::SaveDefaultConfig(TEXT("SaveTemplateQualitySettings"), *Settings, Settings->GetDefaultConfigFilename());
}
