// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"

#include "UObject/ObjectMacros.h"
#include "UObject/Object.h"
#include "Templates/SharedPointer.h"

#include "DisplayClusterConfigurationTypes_Base.generated.h"

class FEditPropertyChain;
struct FDisplayClusterConfigurationTemplateEdit;
struct FPropertyChangedChainEvent;
struct FPropertyChangedEvent;

/**
 * Texture Replace Crop Origin parameter container
 */
USTRUCT(Blueprintable)
struct DISPLAYCLUSTERCONFIGURATION_API FTextureCropOrigin
{
	GENERATED_BODY()

public:
	// Replace texture origin X location, in pixels
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = NDisplay, meta = (DisplayName = "X"))
	int32 X = 0;

	// Replace texture origin Y position, in pixels
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = NDisplay, meta = (DisplayName = "Y"))
	int32 Y = 0;
};

/**
 * Texture Replace Crop Size parameter container
 */
USTRUCT(Blueprintable)
struct DISPLAYCLUSTERCONFIGURATION_API FTextureCropSize
{
	GENERATED_BODY()

public:
	// Replace texture crop width, in pixels
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = NDisplay, meta = (DisplayName = "W"))
	int32 W = 0;

	// Replace texture crop height, in pixels
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = NDisplay, meta = (DisplayName = "H"))
	int32 H = 0;
};

/**
 * Texture Replace Crop parameters container
 */
USTRUCT(Blueprintable)
struct DISPLAYCLUSTERCONFIGURATION_API FDisplayClusterReplaceTextureCropRectangle
{
	GENERATED_BODY()

public:
	FIntRect ToRect() const;

public:
	/** Texture Crop Origin */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = NDisplay, meta = (DisplayName = "Texture Crop Origin"))
	FTextureCropOrigin Origin;

	/** Texture Crop Size */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = NDisplay, meta = (DisplayName = "Texture Crop Size"))
	FTextureCropSize Size;
};

/**
 * All configuration UObjects should inherit from this class.
 */
USTRUCT(Blueprintable)
struct DISPLAYCLUSTERCONFIGURATION_API FDisplayClusterConfigurationRectangle
{
	GENERATED_BODY()

public:
	FDisplayClusterConfigurationRectangle()
		: X(0), Y(0), W(0), H(0)
	{ }

	FDisplayClusterConfigurationRectangle(int32 _X, int32 _Y, int32 _W, int32 _H)
		: X(_X), Y(_Y), W(_W), H(_H)
	{ }

	FIntRect ToRect() const;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = NDisplay)
	int32 X;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = NDisplay)
	int32 Y;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = NDisplay)
	int32 W;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = NDisplay)
	int32 H;
};

/**
 * All configuration UObjects should inherit from this class.
 *
 * In the editor, a property edit of a template (an nDisplay asset's config) that goes through PreEditChange and
 * PostEditChange(Chain)Property, as script edits do, is copied to the archetype instances (the configs of placed stages)
 * in the same transaction. Each field is copied only to instances whose value of that field still equals the template's
 * value before the edit; instances that override the field keep their value. Subobject values (cluster, nodes,
 * viewports) aren't copied: they are templates with their own archetype instances.
 */
UCLASS()
class DISPLAYCLUSTERCONFIGURATION_API UDisplayClusterConfigurationData_Base
	: public UObject
{
	GENERATED_BODY()

public:

	static FName GetExportedObjectsMemberName()
	{
		return GET_MEMBER_NAME_CHECKED(UDisplayClusterConfigurationData_Base, ExportedObjects);
	}
	
	// UObject
	virtual void Serialize(FArchive& Ar) override;
#if WITH_EDITOR
	virtual void PreEditChange(FProperty* PropertyAboutToChange) override;
	virtual void PreEditChange(FEditPropertyChain& PropertyAboutToChange) override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedEvent) override;
#endif
	// ~UObject

#if WITH_EDITOR
	/** Whether a template edit of this member property is copied to archetype instances (false for subobject values, transient and config properties). */
	static bool IsPropagatedToArchetypeInstances(const FProperty* MemberProperty);

private:
	/** Records the value of MemberProperty before the edit and the archetype instances to update. */
	void CaptureTemplateEdit(FProperty* MemberProperty);

	/**
	 * Copies the fields of MemberProperty that the edit changed to the instances recorded by CaptureTemplateEdit that
	 * still had the old value. When bNotifyInstances is set, the updated instances also receive PreEditChange and
	 * PostEditChangeChainProperty (UObject's PostEditChangeChainProperty sends those itself for a member of a template).
	 */
	void PropagateTemplateEdit(FPropertyChangedEvent& PropertyChangedEvent, FEditPropertyChain* PropertyChain, bool bNotifyInstances);

	/** Template edits in progress, by member property. */
	TMap<const FProperty*, TSharedPtr<FDisplayClusterConfigurationTemplateEdit>> TemplateEdits;

	/** Set while PostEditChangeChainProperty runs, so that the PostEditChangeProperty it calls doesn't propagate twice. */
	bool bIsInPostEditChangeChain = false;

	/** Set while PreEditChange(FEditPropertyChain&) runs, so that the PreEditChange(FProperty*) it calls doesn't capture twice. */
	bool bIsInPreEditChangeChain = false;
#endif

#if WITH_EDITOR
protected:
	friend class FDisplayClusterConfiguratorKismetCompilerContext;
	
	/** Called by nDisplay compiler prior to compilation. */
	virtual void OnPreCompile(class FCompilerResultsLog& MessageLog) {}
#endif
	
protected:
	/** Called before saving to collect objects which should be exported as a sub object block. */
	virtual void GetObjectsToExport(TArray<UObject*>& OutObjects) {}

private:
	UPROPERTY(Export)
	TArray<TObjectPtr<UObject>> ExportedObjects;
};

USTRUCT(Blueprintable)
struct DISPLAYCLUSTERCONFIGURATION_API FDisplayClusterConfigurationPolymorphicEntity
{
	GENERATED_BODY()

public:
	// Polymorphic entity type
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = NDisplay)
	FString Type;

	// Generic parameters map
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = NDisplay)
	TMap<FString, FString> Parameters;

#if WITH_EDITORONLY_DATA
	/**
	 * When a custom policy is selected from the details panel.
	 * This is needed in the event a custom policy is selected
	 * but the custom type is a default policy. This allows users
	 * to further customize default policies if necessary.
	 *
	 * EditAnywhere is required so we can manipulate the property
	 * through a handle. Details will hide it from showing.
	 */
	UPROPERTY(EditAnywhere, Category = NDisplay)
	bool bIsCustom = false;
#endif
};

USTRUCT(Blueprintable)
struct DISPLAYCLUSTERCONFIGURATION_API FDisplayClusterConfigurationProjection
	: public FDisplayClusterConfigurationPolymorphicEntity
{
	GENERATED_BODY()

public:
	FDisplayClusterConfigurationProjection();

	/**
	* The ICVFX properties of the viewport will only be displayed in the UI if this function returns true.
	*/
	bool ShouldDisplayICVFXCategory() const;
};

USTRUCT(Blueprintable)
struct DISPLAYCLUSTERCONFIGURATION_API FDisplayClusterConfigurationPostprocess
	: public FDisplayClusterConfigurationPolymorphicEntity
{
	GENERATED_BODY()

public:
	// Control postprocess rendering order. Bigger value rendered last
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = NDisplay)
	int32 Order = -1;
};

USTRUCT(BlueprintType)
struct DISPLAYCLUSTERCONFIGURATION_API FDisplayClusterConfigurationClusterItemReferenceList
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = NDisplay)
	TArray<FString> ItemNames;
};
