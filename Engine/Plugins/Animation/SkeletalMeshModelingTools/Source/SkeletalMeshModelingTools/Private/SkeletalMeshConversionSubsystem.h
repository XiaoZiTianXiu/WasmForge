// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "EditorSubsystem.h"
#include "SkeletalMeshModelingToolsMeshConverter.h"
#include "Templates/UniquePtr.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetCore/ToolsetRegistration.h"

#include "SkeletalMeshConversionSubsystem.generated.h"

class UStaticMesh;

/** How ConvertStaticMeshToSkeletalMesh converts a static mesh: the settings of the Convert to Skeletal Mesh dialog. */
USTRUCT(BlueprintType)
struct FSkeletalMeshConversionOptions
{
	GENERATED_BODY()

	/** The folder of the new assets, "/Path". Empty for the folder of the static mesh. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Location")
	FString DestinationPath;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skeleton")
	EReferenceSkeletonImportOption SkeletonImportOption = EReferenceSkeletonImportOption::CreateNew;

	/** Where the root bone of a new skeleton is. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skeleton")
	ERootBonePlacementOptions RootBonePlacement = ERootBonePlacementOptions::BottomCenter;

	/** The skeleton to use with UseExistingSkeleton, "/Path/Name". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skeleton")
	FString Skeleton;

	/** The skeletal mesh whose skeleton to use with UseExistingSkeletalMesh, "/Path/Name". */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skeleton")
	FString SkeletalMesh;

	/** The bone of an existing skeleton the mesh is bound to. Empty for the root bone. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Skeleton")
	FString BindingBoneName;

	/** Removed from the start of the static mesh's name to name the new assets. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Naming")
	FString PrefixToRemove = TEXT("SM_");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Naming")
	FString SkeletalMeshPrefixToAdd = TEXT("SKM_");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Naming")
	FString SkeletalMeshSuffixToAdd;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Naming")
	FString SkeletonPrefixToAdd = TEXT("SK_");

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Naming")
	FString SkeletonSuffixToAdd;
};

USTRUCT(BlueprintType)
struct FSkeletalMeshConversionResult
{
	GENERATED_BODY()

	/** The new skeletal mesh, "/Path/Name.Name". */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Result")
	FString SkeletalMesh;

	/** Its skeleton, new or existing. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Result")
	FString Skeleton;
};

/**
 * Python and MCP access to the content browser's Convert to Skeletal Mesh action. Errors raise as "[Code:Argument] Message",
 * which Python gets as an exception.
 */
UCLASS()
class USkeletalMeshConversionSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	// UEditorSubsystem
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	// IToolsetProvider
	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}
	virtual UObject* ResolveToolDispatchTarget() const override;

	/**
	 * Converts a static mesh to a skeletal mesh bound to a single bone, with a new skeleton or an existing one. The new assets
	 * are named after the static mesh, with a number added if the name is taken.
	 * @param StaticMesh The mesh to convert, which is not changed.
	 * @param Options How to convert it, as the Convert to Skeletal Mesh dialog sets it.
	 * @return The paths of the new skeletal mesh and of its skeleton.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Conversion")
	FSkeletalMeshConversionResult ConvertStaticMeshToSkeletalMesh(UStaticMesh* StaticMesh, const FSkeletalMeshConversionOptions& Options);

private:
	TUniquePtr<UE::Toolset::FToolsetRegistration> ToolsetRegistration;
};
