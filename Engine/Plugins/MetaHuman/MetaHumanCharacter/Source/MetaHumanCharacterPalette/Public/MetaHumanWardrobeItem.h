// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MetaHumanCharacterPalette.h"
#include "EditorOnlyAssetReference.h"

#include "MetaHumanWardrobeItem.generated.h"

class UMetaHumanItemEditorPipeline;
class UMetaHumanItemPipeline;

UCLASS()
class METAHUMANCHARACTERPALETTE_API UMetaHumanWardrobeItem : public UMetaHumanCharacterPalette
{
	GENERATED_BODY()

public:
	// Wardrobe Items should not be created or modified outside the editor
#if WITH_EDITOR
	/** Set the Pipeline for this Wardrobe Item to use. */
	void SetPipeline(TNotNull<UMetaHumanItemPipeline*> InPipeline);

	/** Create an instanced pipeline of the given class and assign it to this Wardrobe Item. */
	UFUNCTION(meta = (PythonCallable))
	void SetPipelineFromClass(TSubclassOf<UMetaHumanItemPipeline> PipelineClass);

	/** Return the assigned pipeline, or null if one has not been assigned. */
	UFUNCTION(meta = (PythonCallable, ScriptName = "GetPipeline"))
	UMetaHumanItemPipeline* K2_GetPipeline() const;

	const UMetaHumanItemEditorPipeline* GetEditorPipeline() const;
	virtual const UMetaHumanCharacterEditorPipeline* GetPaletteEditorPipeline() const override;

	/**
	 * If this Wardrobe Item is transactional, makes the pipeline objects it owns transactional too,
	 * so that edits to them can be undone.
	 */
	void MarkAuthoringObjectsTransactional();
#endif
	
	TObjectPtr<const UMetaHumanItemPipeline> GetPipeline() const;
	virtual const UMetaHumanCharacterPipeline* GetPalettePipeline() const override;

	/**
	 * Returns true if this Wardrobe Item is its own asset, false if it's a subobject of a Palette.
	 */
	bool IsExternal() const;

	// Begin UObject interface
#if WITH_EDITOR
	virtual bool CanEditChange(const FProperty* InProperty) const override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif
	// End UObject interface

	/** 
	 * The main asset this item represents, e.g. a mesh.
	 */
	UPROPERTY(EditAnywhere, DisplayName = "Principal Asset", Category = "Character", meta = (ShowOnlyInnerProperties))
	FEditorOnlyAssetReference PrincipalAsset;

#if WITH_EDITORONLY_DATA
	UPROPERTY(VisibleAnywhere, Instanced, AdvancedDisplay, DisplayName = "Thumbnail Info", Category = "Thumbnail")
	TObjectPtr<class UThumbnailInfo> ThumbnailInfo;

	/** A selectable texture that will be used as wardrobe item thumbnail in editor */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, DisplayName = "Thumbnail Image", Category = "Thumbnail")
	TSoftObjectPtr<UTexture2D> ThumbnailImage;

	/** An editable text that will be used as thumbnail item name */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, AdvancedDisplay, DisplayName = "Thumbnail Name", Category = "Thumbnail")
	FText ThumbnailName;
#endif

private:
	/** 
	 * The pipeline that will be used to build this Item.
	 * 
	 * Choose the appropriate pipeline for the type of Principal Asset.
	 */
	UPROPERTY(EditAnywhere, Instanced, DisplayName = "Pipeline", Category = "Character")
	TObjectPtr<UMetaHumanItemPipeline> Pipeline;
};
