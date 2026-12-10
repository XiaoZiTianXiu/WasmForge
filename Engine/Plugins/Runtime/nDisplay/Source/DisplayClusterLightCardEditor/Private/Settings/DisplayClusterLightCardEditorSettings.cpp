// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DisplayClusterLightCardEditorSettings.h"

#include "DisplayClusterLightCardEditorLog.h"
#include "LightCardTemplates/DisplayClusterLightCardTemplate.h"

#include "DisplayClusterMeshProjectionRenderer.h"

#include "DisplayClusterLightCardActor.h"
#include "Components/DisplayClusterLabelComponent.h"

#include "Editor/UnrealEdTypes.h"
#include "Engine/Texture.h"
#include "Styling/SlateBrush.h"
#include "Styling/SlateIconFinder.h"

#define LOCTEXT_NAMESPACE "DisplayClusterLightCardEditorSettings"

UDisplayClusterLightCardEditorProjectSettings::UDisplayClusterLightCardEditorProjectSettings()
{
	LightCardTemplateDefaultPath.Path = TEXT("/Game/VP/LightCards");
	LightCardLabelScale = 1.f;
	bDisplayLightCardLabels = false;
	LightCardLabelFlags = EDisplayClusterLabelFlags::DisplayInGame | EDisplayClusterLabelFlags::DisplayInEditor;
}

#if WITH_EDITOR
void UDisplayClusterLightCardEditorProjectSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// Persist config property edits made outside the Project Settings UI (e.g. Python's edit_property). Undo and the
	// label toggles call PostEditChange without a property, and the label visibility and flags aren't config.
	const FProperty* Property = PropertyChangedEvent.MemberProperty ? PropertyChangedEvent.MemberProperty : PropertyChangedEvent.Property;
	if (Property != nullptr && Property->HasAnyPropertyFlags(CPF_Config) && HasAnyFlags(RF_ClassDefaultObject))
	{
		if (!TryUpdateDefaultConfigFile(FString(), false))
		{
			UE_LOG(DisplayClusterLightCardEditorLog, Display, TEXT("%s was not saved to %s; check the file out to save it"),
				*Property->GetName(), *GetDefaultConfigFilename());
		}
	}
}
#endif

const FName FDisplayClusterLightCardEditorRecentItem::Type_LightCard = "LightCard";
const FName FDisplayClusterLightCardEditorRecentItem::Type_Flag = "Flag";
const FName FDisplayClusterLightCardEditorRecentItem::Type_LightCardTemplate = "LightCardTemplate";
const FName FDisplayClusterLightCardEditorRecentItem::Type_Dynamic = "Dynamic";

FText FDisplayClusterLightCardEditorRecentItem::GetItemDisplayName() const
{
	if (ItemType == Type_LightCard)
	{
		return LOCTEXT("LightCardRecentItemName", "Light Card");
	}
	if (ItemType == Type_Flag)
	{
		return LOCTEXT("FlagRecentItemName", "Flag");
	}
	if (const UObject* Object = ObjectPath.LoadSynchronous())
	{
		if (const UClass* Class = Cast<UClass>(Object))
		{
			return Class->GetDisplayNameText();
		}
		
		FString ObjectName = Object->GetName();
		ObjectName.RemoveFromEnd(TEXT("_C"));
		return FText::FromString(MoveTemp(ObjectName));
	}

	return FText::GetEmpty();
}

const FSlateBrush* FDisplayClusterLightCardEditorRecentItem::GetSlateBrush() const
{
	if (ItemType == Type_Dynamic)
	{
		if (const UObject* Object = ObjectPath.LoadSynchronous())
		{
			if (const UClass* Class = Cast<UClass>(Object))
			{
				return FSlateIconFinder::FindIconBrushForClass(Class);
			}
		}
	}

	if (ItemType == Type_LightCard || ItemType == Type_Flag || ItemType == Type_Dynamic)
	{
		return FSlateIconFinder::FindIconBrushForClass(ADisplayClusterLightCardActor::StaticClass());
	}
	
	if (ItemType == Type_LightCardTemplate && !SlateBrush.IsValid())
	{
		if (const UDisplayClusterLightCardTemplate* Template = Cast<UDisplayClusterLightCardTemplate>(ObjectPath.LoadSynchronous()))
		{
			UTexture* Texture = Template->LightCardActor != nullptr ? Template->LightCardActor->Texture.Get() : nullptr;
			if (Texture == nullptr)
			{
				return FSlateIconFinder::FindIconBrushForClass(Template->GetClass());;
			}
			
			if (!SlateBrush.IsValid())
			{
				SlateBrush = MakeShared<FSlateBrush>();
			}
		
			SlateBrush->SetResourceObject(Texture);
			SlateBrush->ImageSize = FVector2D(16.f, 16.f);
		}
	}

	if (SlateBrush.IsValid())
	{
		return &*SlateBrush;
	}

	return nullptr;
}

UDisplayClusterLightCardEditorSettings::UDisplayClusterLightCardEditorSettings()
{
	ProjectionMode = EDisplayClusterMeshProjectionType::Azimuthal;
	RenderViewportType = ELevelViewportType::LVT_Perspective;
	OrthographicViewRotation = FVector::UpVector.Rotation();
	
	bDisplayIcons = true;
    IconScale = 0.5f;
}

#if WITH_EDITOR
void UDisplayClusterLightCardEditorSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	if (HasAnyFlags(RF_ClassDefaultObject))
	{
		SaveConfig();
	}
}
#endif

#undef LOCTEXT_NAMESPACE