// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "DisplayClusterLightCardEditorSettings.generated.h"

enum class EDisplayClusterLabelFlags : uint8;
class UDisplayClusterLightCardTemplate;
struct FSlateBrush;

/**
 * Default settings shared across users of the project (Project Settings > Plugins > nDisplay - ICVFX Editor).
 * Script edits made with edit_property() are saved to the project's DefaultEditor.ini, as the Project Settings UI does;
 * the file must be writable (checked out). Label visibility and flags are set with
 * DisplayClusterLightCardEditorSubsystem.set_light_card_label_settings.
 */
UCLASS(config = Editor, defaultconfig, BlueprintType, meta = (DisplayClusterMultiUserInclude))
class UDisplayClusterLightCardEditorProjectSettings : public UObject
{
	GENERATED_BODY()

public:
	UDisplayClusterLightCardEditorProjectSettings();

#if WITH_EDITOR
	//~ Begin UObject interface
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	//~ End UObject interface
#endif

	/** The default path to save new light card templates */
	UPROPERTY(config, EditAnywhere, Category = Templates)
	FDirectoryPath LightCardTemplateDefaultPath;

	/** The default template to use when creating a new light card */
	UPROPERTY(config, EditAnywhere, Category = Templates)
	TSoftObjectPtr<UDisplayClusterLightCardTemplate> DefaultLightCardTemplate;

	/** The default template to use when creating a new flag */
	UPROPERTY(config, EditAnywhere, Category = Templates)
	TSoftObjectPtr<UDisplayClusterLightCardTemplate> DefaultFlagTemplate;
	
	/** Whether light card labels should be displayed. Handled through the light card editor */
	UPROPERTY()
	bool bDisplayLightCardLabels;
	
	/** Flags for the label */
	UPROPERTY()
	EDisplayClusterLabelFlags LightCardLabelFlags;
	
	/** The scale to use for light card labels */
	UPROPERTY(config, EditAnywhere, Category = Labels)
	float LightCardLabelScale;
};

USTRUCT()
struct FDisplayClusterLightCardEditorRecentItem
{
	GENERATED_BODY()
	
	static const FName Type_LightCard;
	static const FName Type_Flag;
	static const FName Type_LightCardTemplate;
	static const FName Type_Dynamic;

	/** Path of object to instantiate */
	UPROPERTY()
	TSoftObjectPtr<UObject> ObjectPath;
	
	/** Type of item placed */
	UPROPERTY()
	FName ItemType;

	FText GetItemDisplayName() const;
	const FSlateBrush* GetSlateBrush() const;

	bool operator==(const FDisplayClusterLightCardEditorRecentItem& Rhs) const
	{
		return ObjectPath == Rhs.ObjectPath && ItemType == Rhs.ItemType;
	}

private:
	mutable TSharedPtr<FSlateBrush> SlateBrush;
};

/**
 * Editor preferences unique to this user. Edits made with edit_property() are saved to the user's config immediately.
 * Set the view projection with DisplayClusterLightCardEditorSubsystem.set_light_card_editor_projection.
 */
UCLASS(config = EditorPerProjectUserSettings, BlueprintType)
class UDisplayClusterLightCardEditorSettings : public UObject
{
	GENERATED_BODY()

public:
	UDisplayClusterLightCardEditorSettings();

#if WITH_EDITOR
	//~ Begin UObject interface
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	//~ End UObject interface
#endif

	/** Items recently placed by the user */
	UPROPERTY(config)
	TArray<FDisplayClusterLightCardEditorRecentItem> RecentlyPlacedItems;

	/** Last used projection mode user has set */
	UPROPERTY(config)
	uint8 ProjectionMode;

	/** Last used viewport type user has set */
	UPROPERTY(config)
	uint8 RenderViewportType;

	/** Camera rotation, relative to the stage, that a new editor opens with when ProjectionMode is linear and RenderViewportType is orthographic */
	UPROPERTY(config)
	FRotator OrthographicViewRotation;

	/** Display icons in the light card editor where applicable */
	UPROPERTY(config, EditAnywhere, Category = Icons)
	bool bDisplayIcons;

	/** Scale icon size where applicable */
	UPROPERTY(config, EditAnywhere, Category = Icons)
	float IconScale;
};
