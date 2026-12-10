// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "EditorSubsystem.h"
#include "Engine/EngineTypes.h"
#include "SkeletalMeshEditorScriptingTypes.h"
#include "Templates/UniquePtr.h"
#include "ToolsetCore/ToolsetProvider.h"
#include "ToolsetCore/ToolsetRegistration.h"
#include "UObject/ObjectKey.h"

#include "SkeletalMeshEditorSubsystem.generated.h"

#define UE_API SKELETALMESHEDITOR_API

DECLARE_LOG_CATEGORY_EXTERN(LogSkeletalMeshEditorSubsystem, Log, All);

class USkeletalMesh;
class USkeleton;
class UMaterialInterface;
class UPhysicsAsset;

/**
 * Blueprint enum to query skeleton curves
 */
UENUM(BlueprintType)
enum class ESkelSubSysQueryCurvesMetatdataNamesFilter : uint8
{
	/** Query all metadata curves */
	All,
	/** Query only morph target metadata curves */
	MorphTargetOnly,
	/** Query only material metadata curves */
	MaterialOnly
};

/**
 * Subsystem for exposing skeletal mesh functionality to scripts.
 *
 * The functions tagged PythonCallable edit a skeletal mesh the way the Skeletal Mesh Editor does, by name: bones,
 * sockets, material slots, morph targets and skin weight profiles are named, and LODs and sections indexed as the
 * editor shows them. Asset paths are content browser virtual paths, also inside property values, which use the
 * Unreal text export format. Every change is one undo step, except the imports. Errors raise, with a message
 * starting with "[Code:Argument]", the code being InvalidArgument, NotFound, ReadOnly or OperationFailed.
 * Assets are not saved. They are also MCP tools (AICallable), registered with the toolset registry when the subsystem
 * is loaded.
 *
 * The older Blueprint functions return false or log on failure instead.
 */
UCLASS(MinimalAPI)
class USkeletalMeshEditorSubsystem : public UEditorSubsystem, public IToolsetProvider
{
	GENERATED_BODY()

public:
	UE_API USkeletalMeshEditorSubsystem();

	// UEditorSubsystem
	UE_API virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	UE_API virtual void Deinitialize() override;

	// IToolsetProvider
	virtual bool UsesInstanceDispatch() const override
	{
		return true;
	}
	UE_API virtual UObject* ResolveToolDispatchTarget() const override;

	/** Regenerate LODs of the mesh
	 *
	 * @param SkeletalMesh	The mesh that will regenerate LOD
	 * @param NewLODCount	Set valid value (>0) if you want to change LOD count.
	 *						Otherwise, it will use the current LOD and regenerate
	 * @param bRegenerateEvenIfImported	If this is true, it only regenerate even if this LOD was imported before
	 *									If false, it will regenerate for only previously auto generated ones
	 * @param bGenerateBaseLOD If this is true and there is some reduction data, the base LOD will be reduce according to the settings
	 * @return	true if succeed. If mesh reduction is not available this will return false.
	 * Scripts: prefer GenerateLODs, which raises errors.
	 */
	UFUNCTION(BlueprintCallable, Category = "Skeletal Mesh Utilities", meta = (ScriptMethod))
	static UE_API bool RegenerateLOD(USkeletalMesh* SkeletalMesh, int32 NewLODCount = 0, bool bRegenerateEvenIfImported = false, bool bGenerateBaseLOD = false);

	/** Get number of mesh vertices for an LOD of a Skeletal Mesh
	 *
	 * @param SkeletalMesh		Mesh to get number of vertices from.
	 * @param LODIndex			Index of the mesh LOD.
	 * @return Number of vertices. Returns 0 if invalid mesh or LOD index.
	 */
	UFUNCTION(BlueprintPure, Category = "Skeletal Mesh Utilities")
	UE_API int32 GetNumVerts(USkeletalMesh* SkeletalMesh, int32 LODIndex);

	/** Get number of sections for a LOD of a Skeletal Mesh
	 *
	 * @param SkeletalMesh		Mesh to get number of vertices from.
	 * @param LODIndex			Index of the mesh LOD.
	 * @return Number of sections. Returns INDEX_NONE if invalid mesh or LOD index.
	 */
	UFUNCTION(BlueprintPure, Category = "Skeletal Mesh Utilities")
	UE_API int32 GetNumSections(USkeletalMesh* SkeletalMesh, int32 LODIndex);

	/** Get bRecomputeTangent from a section of a LOD of a Skeletal Mesh
	 *
	 * @param SkeletalMesh			Mesh to get number of vertices from.
	 * @param LodIndex				Index of the mesh LOD.
	 * @param SectionIndex			Index of the LOD section.
	 * @param bOutRecomputeTangent	The function will set the bRecomputeTangent used by the section
	 * @return false if invalid mesh or LOD index or section index.
	 */
	UFUNCTION(BlueprintPure, Category = "Skeletal Mesh Utilities")
	UE_API bool GetSectionRecomputeTangent(const USkeletalMesh* SkeletalMesh, const int32 LODIndex, const int32 SectionIndex, bool& bOutRecomputeTangent);

	/** Set bRecomputeTangent for a section of a LOD of a Skeletal Mesh.
	 *
	 * @param SkeletalMesh			Mesh to get number of vertices from.
	 * @param LodIndex				Index of the mesh LOD.
	 * @param SectionIndex			Index of the LOD section.
	 * @param bRecomputeTangent	The function will set the bRecomputeTangent used by the section
	 * @return false if invalid mesh or LOD index or section index.
	 */
	UFUNCTION(BlueprintCallable, Category = "Skeletal Mesh Utilities")
	UE_API bool SetSectionRecomputeTangent(USkeletalMesh* SkeletalMesh, const int32 LODIndex, const int32 SectionIndex, const bool bRecomputeTangent);

	/** Get RecomputeTangentsVertexMaskChannel from a section of a LOD of a Skeletal Mesh
	 *
	 * @param SkeletalMesh			Mesh to get number of vertices from.
	 * @param LodIndex				Index of the mesh LOD.
	 * @param SectionIndex			Index of the LOD section.
	 * @param OutRecomputeTangentsVertexMaskChannel	The function will set the RecomputeTangentsVertexMaskChannel used by the section
	 * @return false if invalid mesh or LOD index or section index.
	 */
	UFUNCTION(BlueprintPure, Category = "Skeletal Mesh Utilities")
	UE_API bool GetSectionRecomputeTangentsVertexMaskChannel(const USkeletalMesh* SkeletalMesh, const int32 LODIndex, const int32 SectionIndex, uint8& OutRecomputeTangentsVertexMaskChannel);

	/** Set RecomputeTangentsVertexMaskChannel for a section of a LOD of a Skeletal Mesh.
	 *
	 * @param SkeletalMesh			Mesh to get number of vertices from.
	 * @param LodIndex				Index of the mesh LOD.
	 * @param SectionIndex			Index of the LOD section.
	 * @param RecomputeTangentsVertexMaskChannel	The function will set the RecomputeTangentsVertexMaskChannel used by the section
	 * @return false if invalid mesh or LOD index or section index.
	 */
	UFUNCTION(BlueprintCallable, Category = "Skeletal Mesh Utilities")
	UE_API bool SetSectionRecomputeTangentsVertexMaskChannel(USkeletalMesh* SkeletalMesh, const int32 LODIndex, const int32 SectionIndex, const uint8 RecomputeTangentsVertexMaskChannel);

	/** Get bCastShadow from a section of a LOD of a Skeletal Mesh
	 *
	 * @param SkeletalMesh			Mesh to get number of vertices from.
	 * @param LodIndex				Index of the mesh LOD.
	 * @param SectionIndex			Index of the LOD section.
	 * @param bOutCastShadow	The function will set the bCastShadow used by the section
	 * @return false if invalid mesh or LOD index or section index.
	 */
	UFUNCTION(BlueprintPure, Category = "Skeletal Mesh Utilities")
	UE_API bool GetSectionCastShadow(const USkeletalMesh* SkeletalMesh, const int32 LODIndex, const int32 SectionIndex, bool& bOutCastShadow);

	/** Set bCastShadow for a section of a LOD of a Skeletal Mesh.
	 *
	 * @param SkeletalMesh			Mesh to get number of vertices from.
	 * @param LodIndex				Index of the mesh LOD.
	 * @param SectionIndex			Index of the LOD section.
	 * @param bCastShadow	The function will set the bCastShadow used by the section
	 * @return false if invalid mesh or LOD index or section index.
	 */
	UFUNCTION(BlueprintCallable, Category = "Skeletal Mesh Utilities")
	UE_API bool SetSectionCastShadow(USkeletalMesh* SkeletalMesh, const int32 LODIndex, const int32 SectionIndex, const bool bCastShadow);

	/** Get bVisibleInRayTracing from a section of a LOD of a Skeletal Mesh
	 *
	 * @param SkeletalMesh			Mesh to get number of vertices from.
	 * @param LodIndex				Index of the mesh LOD.
	 * @param SectionIndex			Index of the LOD section.
	 * @param bOutVisibleInRayTracing	The function will set the bVisibleInRayTracing used by the section
	 * @return false if invalid mesh or LOD index or section index.
	 */
	UFUNCTION(BlueprintPure, Category = "Skeletal Mesh Utilities")
	UE_API bool GetSectionVisibleInRayTracing(const USkeletalMesh* SkeletalMesh, const int32 LODIndex, const int32 SectionIndex, bool& bOutVisibleInRayTracing);

	/** Set bVisibleInRayTracing for a section of a LOD of a Skeletal Mesh.
	 *
	 * @param SkeletalMesh			Mesh to get number of vertices from.
	 * @param LodIndex				Index of the mesh LOD.
	 * @param SectionIndex			Index of the LOD section.
	 * @param bVisibleInRayTracing	The function will set the bVisibleInRayTracing used by the section
	 * @return false if invalid mesh or LOD index or section index.
	 */
	UFUNCTION(BlueprintCallable, Category = "Skeletal Mesh Utilities")
	UE_API bool SetSectionVisibleInRayTracing(USkeletalMesh* SkeletalMesh, const int32 LODIndex, const int32 SectionIndex, const bool bVisibleInRayTracing);

	/** Get the overlay material for a material slot in a Skeletal Mesh.
	 *
	 * @param SkeletalMesh			Mesh to get material overlay from.
	 * @param SlotIndex				Index of the skeletal mesh material slot.
	 * @return the material interface or null if there is no overlay material.
	 */
	UFUNCTION(BlueprintPure, Category = "Skeletal Mesh Utilities")
	UE_API UMaterialInterface* GetMaterialSlotOverlayMaterial(const USkeletalMesh* SkeletalMesh, const int32 SlotIndex);

	/** Set the overlay material for a material slot in a Skeletal Mesh.
	 *
	 * @param SkeletalMesh			Mesh to set material overlay to.
	 * @param SlotIndex				Index of the skeletal mesh material slot.
	 * @param NewSectionOverlayMaterial	The function will set the OverlayMaterial used by the slot
	 * @return false if invalid mesh or material slot index is invalid.
	 * Scripts: prefer SetMaterialSlotProperties, which raises errors.
	 */
	UFUNCTION(BlueprintCallable, Category = "Skeletal Mesh Utilities")
	UE_API bool SetMaterialSlotOverlayMaterial(USkeletalMesh* SkeletalMesh, const int32 SlotIndex, UMaterialInterface* NewSectionOverlayMaterial);

	/** Get the overlay material for a Skeletal Mesh.
	 *
	 * @param SkeletalMesh			Mesh to get the material overlay from.
	 * @return the material interface or null if there is no material.
	 */
	UFUNCTION(BlueprintPure, Category = "Skeletal Mesh Utilities")
	UE_API UMaterialInterface* GetSkeletalMeshOverlayMaterial(const USkeletalMesh* SkeletalMesh);

	/** Set the overlay material for a Skeletal Mesh.
	 *
	 * @param SkeletalMesh					Mesh to set material overlay to.
	 * @param NewOverlayMaterial		the OverlayMaterial we set for the skeletal mesh
	 * @return false if invalid mesh.
	 */
	UFUNCTION(BlueprintCallable, Category = "Skeletal Mesh Utilities")
	UE_API bool SetSkeletalMeshOverlayMaterial(USkeletalMesh* SkeletalMesh, UMaterialInterface* NewOverlayMaterial);

	/**
	 * Gets the material slot used for a specific LOD section.
	 * @param	SkeletalMesh		SkeletalMesh to get the material index from.
	 * @param	LODIndex			Index of the StaticMesh LOD.
	 * @param	SectionIndex		Index of the StaticMesh Section.
	 * @return  MaterialSlotIndex	Index of the material slot used by the section or INDEX_NONE in case of error.
	 */
	UFUNCTION(BlueprintCallable, Category = "Skeletal Mesh Utilities")
	UE_API int32 GetLODMaterialSlot(USkeletalMesh* SkeletalMesh, int32 LODIndex, int32 SectionIndex);

	/** Rename a socket within a skeleton
	 * @param SkeletalMesh	The mesh inside which we are renaming a socket
	 * @param OldName       The old name of the socket
	 * @param NewName		The new name of the socket
	 * @return true if the renaming succeeded.
	 * Scripts: prefer SetSocketName, which raises errors.
	 */
	UFUNCTION(BlueprintCallable, Category = "Skeletal Mesh Utilities", meta = (ScriptMethod))
	static UE_API bool RenameSocket(USkeletalMesh* SkeletalMesh, FName OldName, FName NewName);

	/** Remove a socket from a skeletal mesh
	 * @param SkeletalMesh	The mesh from which we are removing a socket
	 * @param SocketName    The name of the socket to remove
	 * @return true if the removal succeeded.
	 * Scripts: prefer RemoveSockets, which raises errors.
	 */
	UFUNCTION(BlueprintCallable, Category = "Skeletal Mesh Utilities", meta = (ScriptMethod))
	static UE_API bool RemoveSocket(USkeletalMesh* SkeletalMesh, FName SocketName);

	/** Get the parent bone name of a bone in a skeletal mesh.
	 * @param SkeletalMesh  The mesh to query.
	 * @param BoneName      The name of the bone to query.
	 * @return The name of the parent bone, or NAME_None if the bone is the root or does not exist.
	 */
	UFUNCTION(BlueprintCallable, Category = "Skeletal Mesh Utilities", meta = (ScriptMethod))
	static UE_API FName GetBoneParent(const USkeletalMesh* SkeletalMesh, FName BoneName);

	/** Get the direct children of a bone in a skeletal mesh.
	 * @param SkeletalMesh  The mesh to query.
	 * @param BoneName      The name of the bone to query.
	 * @return An array of bone names that are direct children of the given bone.
	 */
	UFUNCTION(BlueprintCallable, Category = "Skeletal Mesh Utilities", meta = (ScriptMethod))
	static UE_API TArray<FName> GetBoneChildren(const USkeletalMesh* SkeletalMesh, FName BoneName);

	/**
	 * Retrieve the number of LOD contain in the specified skeletal mesh.
	 *
	 * @param SkeletalMesh: The static mesh we import or re-import a LOD.
	 *
	 * @return The LOD number.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh")
	static UE_API int32 GetLODCount(USkeletalMesh* SkeletalMesh);

	/**
	 * Import or re-import a LOD into the specified base mesh. If the LOD do not exist it will import it and add it to the base static mesh. If the LOD already exist it will re-import the specified LOD.
	 *
	 * @param BaseSkeletalMesh: The static mesh we import or re-import a LOD.
	 * @param LODIndex: The index of the LOD to import or re-import. Valid value should be between 0 and the base skeletal mesh LOD number. Invalid value will return INDEX_NONE
	 * @param SourceFilename: The fbx source filename. If we are re-importing an existing LOD, it can be empty in this case it will use the last import file. Otherwise it must be an existing fbx file.
	 *
	 * @return The index of the LOD that was imported or re-imported. Will return INDEX_NONE if anything goes bad.
	 * Scripts: prefer ImportLODFromFile, which raises errors.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh")
	static UE_API int32 ImportLOD(USkeletalMesh* BaseMesh, const int32 LODIndex, const FString& SourceFilename);

	/** Remove all the specified LODs. This function will remove all the valid LODs in the list.
	 * Valid LOD is any LOD greater then 0 that exist in the skeletalmesh. We cannot remove the base LOD 0.
	 *
	 * @param SkeletalMesh	The mesh inside which we are renaming a socket
	 * @param ToRemoveLODs	The LODs we need to remove
	 * @return true if the successfully remove all the LODs. False otherwise, but evedn if it return false it
	 * will have removed all valid LODs.
	 * Scripts: prefer RemoveLOD, which raises errors.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh", meta=(ScriptName="RemoveLods;RemoveLODs"))
	static UE_API bool RemoveLODs(USkeletalMesh* BaseMesh, const TArray<int32> ToRemoveLODs);

	/**
	 * This function will strip all triangle in the specified LOD that don't have any UV area pointing on a black pixel in the TextureMask.
	 * We use the UVChannel 0 to find the pixels in the texture.
	 *
	 * @Param SkeletalMesh: The skeletalmesh we want to optimize
	 * @Param LODIndex: The LOD we want to optimize
	 * @Param TextureMask: The texture containing the stripping mask. non black pixel strip triangle, black pixel keep them.
	 * @Param Threshold: The threshold we want when comparing the texture value with zero.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh")
	static UE_API bool StripLODGeometry(USkeletalMesh* SkeletalMesh, const int32 LODIndex, UTexture2D* TextureMask, const float Threshold);
	
	/**
	 * Re-import the specified skeletal mesh and all the custom LODs.
	 *
	 * @param SkeletalMesh: is the skeletal mesh we import or re-import a LOD.
	 *
	 * @return true if re-import works, false otherwise see log for explanation.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh", meta=(ScriptName="ReimportAllCustomLods;ReimportAllCustomLODs"))
	static UE_API bool ReimportAllCustomLODs(USkeletalMesh* SkeletalMesh);

	/**
	 * Copy the build options with the specified LOD build settings.
	 * @param SkeletalMesh - Mesh to process.
	 * @param LodIndex - The LOD we get the reduction settings.
	 * @param OutBuildOptions - The build settings where we copy the build options.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh")
	static UE_API void GetLodBuildSettings(const USkeletalMesh* SkeletalMesh, const int32 LodIndex, FSkeletalMeshBuildSettings& OutBuildOptions);

	/**
	 * Set the LOD build options for the specified LOD index.
	 * @param SkeletalMesh - Mesh to process.
	 * @param LodIndex - The LOD we will apply the build settings.
	 * @param BuildOptions - The build settings we want to apply to the LOD.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh")
	static UE_API void SetLodBuildSettings(USkeletalMesh* SkeletalMesh, const int32 LodIndex, const FSkeletalMeshBuildSettings& BuildOptions);

	/**
	 * This function creates a PhysicsAsset for the given SkeletalMesh with the same settings as if it were created through FBX import
	 *
	 * @Param SkeletalMesh: The SkeletalMesh we want to create the PhysicsAsset for
	 * @Param bSetToMesh: If true the created physics asset will be used by the skeletal mesh.
	 * @Param LodIndex: Use the specified LOD to create the physics asset.
	 * Scripts: prefer CreatePhysicsAssetAtPath, which raises errors.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh")
	static UE_API UPhysicsAsset* CreatePhysicsAsset(USkeletalMesh* SkeletalMesh, bool bSetToMesh = true, int32 LodIndex = 0);

	/**
	 * Checks whether a physics asset is compatible with the given SkeletalMesh
	 *
	 * @param TargetMesh The mesh to test for compatibility
	 * @param PhysicsAsset The PhysicsAsset to test for compatibility
	 *
	 * @return Whether the physics asset is compatible with the target SkeletalMesh
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh")
	static UE_API bool IsPhysicsAssetCompatible(USkeletalMesh* TargetMesh, UPhysicsAsset* PhysicsAsset);

	/**
	 * Assigns a PhysicsAsset to the given SkeletalMesh if it is compatible. Passing
	 * nullptr / None as the physics asset will always succeed and will clear the
	 * physics asset assignment for the target SkeletalMesh
	 *
	 * @param TargetMesh The mesh to attempt to assign the PhysicsAsset to
	 * @param PhysicsAsset The physics asset to assign to the provided mesh (or nullptr/None)
	 *
	 * @return Whether the physics asset was successfully assigned to the mesh
	 * Scripts: prefer SetMeshProperties, which raises errors.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh")
	static UE_API bool AssignPhysicsAsset(USkeletalMesh* TargetMesh, UPhysicsAsset* PhysicsAsset);

	/**
	 * Set morph targets has generated by engine.
	 * 
	 * @param TargetMesh The mesh to convert morph targets to generated by engine.
	 * @param OptionalNames The names of morph targets to convert. If the array is empty all morph will be converted.
	 * @return Return true if the target mesh was modified, false otherwise.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh")
	static UE_API bool SetMorphTargetsToGeneratedByEngine(USkeletalMesh* TargetMesh, const TArray<FString>& OptionalNames);

	/**
	 * Set morph targets has generated by engine for all skeletalmesh in the content.
	 *
	 * @param OptionalNames The names of morph targets to convert. If the array is empty all morph will be converted.
	 * @param OptionalPaths The paths list use to filter the research of the skeletal meshes. If the array is empty we will find all skeletal meshes.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh")
	static UE_API void SetMorphTargetsToGeneratedByEngineForAllSkeletalMesh(const TArray<FString>& OptionalNames, const TArray<FName>& OptionalPaths);

	/**
	* Get morph targets marked as generated by engine.
	* 
	* @param TargetMesh The mesh to get morph targets.
	* @param OutNames - Receive the names of morph targets marked as generated by engine
	*/
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh")
	static UE_API void GetMorphTargetsGeneratedByEngine(USkeletalMesh* TargetMesh, TArray<FName>& OutNames);

	/** Sets Skeletal Mesh Flag bAllowCPUAccess on all LOD levels. */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh")
	static UE_API void SetAllowCPUAccess(USkeletalMesh* TargetMesh, bool bAllowCPUAccess);

	/**
	 * Retrieve all curve metadata name from the skeleton.
	 * 
	 * @param TargetSkeleton The skeleton we query the data from.
	 * @param OutNames - Receive all the name of the curves that has metadata in the skeleton.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | Skeleton")
	static UE_API void GetSkeletonCurveMetaDataNames(const USkeleton* TargetSkeleton, TArray<FName>& OutNames, ESkelSubSysQueryCurvesMetatdataNamesFilter Filter);

	/**
	 * Append an existing clothing data entry (a UClothingAssetBase created and outered to SkeletalMesh) to a SkeletalMesh
	 * The new entry is NOT bound to any section — call BindClothingDataToSection for that.
	 *
	 * @param SkeletalMesh       Target Skeletal Mesh.
	 * @param ClothingData       Clothing data object to add. Must be outered to SkeletalMesh.
	 * @param ClothingDataName   Desired name for the entry. If NAME_None, the wrapper's current name is used. If specified and already taken on the mesh, the call fails.
	 * @param OutAssignedName    Populated on success with the entry's actual final name.
	 * @param OutErrorMessage    Populated on failure with the reason.
	 * @return true on success; false and OutErrorMessage set otherwise.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh", meta = (Keywords = "Skeletal Mesh Add Clothing Data"))
	static UE_API bool AddClothingData(
		USkeletalMesh* SkeletalMesh,
		UClothingAssetBase* ClothingData,
		FName ClothingDataName,
		FName& OutAssignedName,
		FString& OutErrorMessage);

	/**
	 * Remove a clothing data entry from a SkeletalMesh by name.
	 * Any sections that were bound to this entry are automatically unbound first.
	 * Equivalent to deleting the entry from the Skeletal Mesh's Clothing details-panel array.
	 *
	 * @param SkeletalMesh       Target Skeletal Mesh.
	 * @param ClothingDataName   Name of the entry to remove (as returned by AddClothingData).
	 * @param OutErrorMessage    Populated on failure with the reason (e.g. entry not found).
	 * @return true on success; false and OutErrorMessage set otherwise.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh", meta = (Keywords = "Skeletal Mesh Remove Clothing Data"))
	static UE_API bool RemoveClothingData(
		USkeletalMesh* SkeletalMesh,
		FName ClothingDataName,
		FString& OutErrorMessage);

	/**
	 * Bind an existing clothing data entry (identified by name) to a specific LOD + section on the Skeletal Mesh.
	 * Mirrors the editor "Apply Clothing Asset" section context-menu action.
	 *
	 * @param SkeletalMesh       Target Skeletal Mesh.
	 * @param ClothingDataName   Name of the entry to bind (must already exist - see AddClothingData )
	 * @param LODIndex           Skeletal Mesh LOD to bind to.
	 * @param SectionIndex       Section within that LOD to bind to.
	 * @param ClothingLODIndex   LOD within the clothing entry to use (0 for the base LOD).
	 * @param OutErrorMessage    Populated on failure with the reason.
	 * @return true on success; false and OutErrorMessage set otherwise.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh", meta = (Keywords = "Skeletal Mesh Bind Clothing Section"))
	static UE_API bool BindClothingDataToSection(
		USkeletalMesh* SkeletalMesh,
		FName ClothingDataName,
		int32 LODIndex,
		int32 SectionIndex,
		int32 ClothingLODIndex,
		FString& OutErrorMessage);

	/**
	 * Unbind whatever clothing is on a specific LOD + section.
	 * Mirrors the editor "Remove Clothing Data" section context-menu action.
	 * The corresponding clothing data entry itself remains ( see RemoveClothingData )
	 *
	 * @param SkeletalMesh       Target Skeletal Mesh.
	 * @param LODIndex           Skeletal Mesh LOD to unbind.
	 * @param SectionIndex       Section within that LOD to unbind.
	 * @param OutErrorMessage    Populated on failure (e.g. no clothing was bound there).
	 * @return true if a binding was removed; false with OutErrorMessage set otherwise.
	 */
	UFUNCTION(BlueprintCallable, Category = "Editor Scripting | SkeletalMesh", meta = (Keywords = "Skeletal Mesh Unbind Clothing Section"))
	static UE_API bool UnbindClothingDataFromSection(
		USkeletalMesh* SkeletalMesh,
		int32 LODIndex,
		int32 SectionIndex,
		FString& OutErrorMessage);

	// Mesh

	/** @param SkeletalMesh The mesh to describe. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API FSkeletalMeshEditorMeshInfo GetMeshInfo(USkeletalMesh* SkeletalMesh) const;

	/** The skeletal meshes open in the Skeletal Mesh Editor. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API TArray<USkeletalMesh*> ListOpenMeshes() const;

	/**
	 * The editable properties of the mesh, by name, with their values in text. The materials, LODs, morph targets,
	 * skin weight profiles and clothing are edited with their own functions and are not listed.
	 * @param SkeletalMesh The mesh to read.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API TMap<FString, FString> GetMeshProperties(USkeletalMesh* SkeletalMesh) const;

	/**
	 * Sets properties GetMeshProperties lists, all or none: every value is checked before any is set.
	 * @param SkeletalMesh The mesh to edit.
	 * @param Properties Property name to value, in Unreal text export format, e.g. as GetMeshProperties returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API void SetMeshProperties(USkeletalMesh* SkeletalMesh, const TMap<FString, FString>& Properties);

	/**
	 * Creates a physics asset for the mesh, with the bodies the editor creates by default.
	 * @param SkeletalMesh The mesh the bodies are created for.
	 * @param AssetPath The new asset, "/Path/Name".
	 * @param bAssign Whether the mesh uses the new physics asset.
	 * @return The path of the new asset.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API FString CreatePhysicsAssetAtPath(USkeletalMesh* SkeletalMesh, const FString& AssetPath, bool bAssign = true);

	// Bones

	/**
	 * The bones of the reference skeleton of the mesh, parents first, with their reference pose transforms. The mesh keeps
	 * its own reference pose, which can differ from the one of its skeleton.
	 * @param SkeletalMesh The mesh to read.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API TArray<FSkeletalMeshEditorBoneInfo> ListBones(USkeletalMesh* SkeletalMesh) const;

	/**
	 * The reference pose transform of a bone of the mesh, as ListBones returns it.
	 * @param SkeletalMesh The mesh to read.
	 * @param BoneName The bone to read.
	 * @param bComponentSpace Whether the transform is relative to the root of the mesh, rather than to the parent bone.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API FTransform GetReferencePoseBoneTransform(USkeletalMesh* SkeletalMesh, const FString& BoneName, bool bComponentSpace = false) const;

	/**
	 * The bones selected in the Skeletal Mesh Editor the mesh is open in. Raises if the mesh is not open in one.
	 * @param SkeletalMesh The mesh whose editor to read.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API TArray<FString> GetSelectedBones(USkeletalMesh* SkeletalMesh) const;

	/**
	 * Selects bones in the Skeletal Mesh Editor the mesh is open in, replacing the selection. Raises if the mesh is not open in one.
	 * @param SkeletalMesh The mesh whose editor to edit.
	 * @param BoneNames The bones to select, none to clear the selection.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API void SetSelectedBones(USkeletalMesh* SkeletalMesh, const TArray<FString>& BoneNames);

	// Preview pose. The bone transforms of the pose the Skeletal Mesh Editor the mesh is open in previews, which are not
	// saved in the mesh, as its details panel edits them. They raise if the mesh is not open in one, or if the preview
	// plays an animation Blueprint.

	/**
	 * @param SkeletalMesh The mesh whose preview to read.
	 * @param BoneName The bone to read.
	 * @param bWorldSpace Whether the transform is in world space, rather than relative to the parent bone.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API FTransform GetPreviewBoneTransform(USkeletalMesh* SkeletalMesh, const FString& BoneName, bool bWorldSpace = false) const;

	/**
	 * Moves a bone of the preview pose, its children following.
	 * @param SkeletalMesh The mesh whose preview to edit.
	 * @param BoneName The bone to move.
	 * @param Transform The new transform of the bone.
	 * @param bWorldSpace Whether Transform is in world space, rather than relative to the parent bone.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API void SetPreviewBoneTransform(USkeletalMesh* SkeletalMesh, const FString& BoneName, const FTransform& Transform, bool bWorldSpace = false);

	/**
	 * Puts bones of the preview pose back to the pose without edits.
	 * @param SkeletalMesh The mesh whose preview to edit.
	 * @param BoneNames The bones to reset, all of them if empty.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API void ResetPreviewBoneTransforms(USkeletalMesh* SkeletalMesh, const TArray<FString>& BoneNames);

	// Sockets. A socket is found on the mesh first, then on its skeleton.

	/**
	 * The sockets of the mesh and of its skeleton.
	 * @param SkeletalMesh The mesh to read.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API TArray<FSkeletalMeshEditorSocketInfo> ListSockets(USkeletalMesh* SkeletalMesh) const;

	/**
	 * @param SkeletalMesh The mesh to add the socket to.
	 * @param SocketName The name of the new socket, which no other socket of the mesh or its skeleton has.
	 * @param BoneName The bone the socket is attached to.
	 * @param Transform Relative to the bone.
	 * @param bAddToSkeleton Whether the socket belongs to the skeleton, and so to every mesh using it, rather than to the mesh.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API FSkeletalMeshEditorSocketInfo AddSocket(USkeletalMesh* SkeletalMesh, const FString& SocketName, const FString& BoneName, const FTransform& Transform, bool bAddToSkeleton = false);

	/**
	 * The editable properties of a socket (its transform relative to its bone), with their values in text.
	 * @param SkeletalMesh The mesh to read.
	 * @param SocketName The socket to read.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API TMap<FString, FString> GetSocketProperties(USkeletalMesh* SkeletalMesh, const FString& SocketName) const;

	/**
	 * Sets properties GetSocketProperties lists, all or none.
	 * @param SkeletalMesh The mesh to edit.
	 * @param SocketName The socket to edit.
	 * @param Properties Property name to value, in Unreal text export format, e.g. as GetSocketProperties returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API FSkeletalMeshEditorSocketInfo SetSocketProperties(USkeletalMesh* SkeletalMesh, const FString& SocketName, const TMap<FString, FString>& Properties);

	/**
	 * Attaches a socket to another bone, keeping its transform relative to the bone.
	 * @param SkeletalMesh The mesh to edit.
	 * @param SocketName The socket to attach.
	 * @param BoneName The bone to attach it to.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API FSkeletalMeshEditorSocketInfo SetSocketBone(USkeletalMesh* SkeletalMesh, const FString& SocketName, const FString& BoneName);

	/**
	 * Renames a socket, and the preview assets attached to it follow. A mesh socket overriding a skeleton socket is renamed with it.
	 * @param SkeletalMesh The mesh to edit.
	 * @param SocketName The socket to rename.
	 * @param NewName The new name, which no other socket of the mesh or its skeleton has.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API FSkeletalMeshEditorSocketInfo SetSocketName(USkeletalMesh* SkeletalMesh, const FString& SocketName, const FString& NewName);

	/**
	 * Removes sockets from the mesh, and from its skeleton for the sockets it has.
	 * @param SkeletalMesh The mesh to edit.
	 * @param SocketNames The sockets to remove.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API void RemoveSockets(USkeletalMesh* SkeletalMesh, const TArray<FString>& SocketNames);

	// LODs

	/** @param SkeletalMesh The mesh to read. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API TArray<FSkeletalMeshEditorLODInfo> ListLODs(USkeletalMesh* SkeletalMesh) const;

	/**
	 * The editable LOD settings (screen size, reduction and build settings...), with their values in text.
	 * @param SkeletalMesh The mesh to read.
	 * @param LODIndex The LOD to read.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API TMap<FString, FString> GetLODProperties(USkeletalMesh* SkeletalMesh, int32 LODIndex) const;

	/**
	 * Sets properties GetLODProperties lists, all or none. New reduction settings apply when the LODs are generated again, see GenerateLODs.
	 * @param SkeletalMesh The mesh to edit.
	 * @param LODIndex The LOD to edit.
	 * @param Properties Property name to value, in Unreal text export format, e.g. as GetLODProperties returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API FSkeletalMeshEditorLODInfo SetLODProperties(USkeletalMesh* SkeletalMesh, int32 LODIndex, const TMap<FString, FString>& Properties);

	/**
	 * Sets the number of LODs, as the LOD count of the editor's details panel does: LODs added are generated by reduction
	 * with their default settings, and the last LODs are removed. With the current count, the LODs generated by reduction
	 * are generated again with their settings. Raises if a previous call on the mesh has not completed yet.
	 * @param SkeletalMesh The mesh to edit.
	 * @param LODCount The number of LODs, at least 1.
	 * @return Await it; its Value is the mesh once built.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API USkeletalMeshEditorAsyncResult* GenerateLODs(USkeletalMesh* SkeletalMesh, int32 LODCount);

	/**
	 * Imports a LOD from a file (FBX, glTF... as the import supports), replacing it, or adding it after the last one.
	 * Raises if a previous call on the mesh has not completed yet.
	 * @param SkeletalMesh The mesh to edit.
	 * @param LODIndex The LOD to replace, from 1, or the number of LODs to add one.
	 * @param FilePath The file to import, on disk.
	 * @return Await it; its Value is the mesh once built.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API USkeletalMeshEditorAsyncResult* ImportLODFromFile(USkeletalMesh* SkeletalMesh, int32 LODIndex, const FString& FilePath);

	/**
	 * Removes a LOD other than the first one.
	 * @param SkeletalMesh The mesh to edit.
	 * @param LODIndex The LOD to remove, from 1.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API void RemoveLOD(USkeletalMesh* SkeletalMesh, int32 LODIndex);

	// Sections. A section split into chunks by the build is one section, as in the editor.

	/**
	 * @param SkeletalMesh The mesh to read.
	 * @param LODIndex The LOD whose sections to list.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API TArray<FSkeletalMeshEditorSectionInfo> ListSections(USkeletalMesh* SkeletalMesh, int32 LODIndex) const;

	/**
	 * Sets the settings of a section, e.g. edited from the ones ListSections returns.
	 * @param SkeletalMesh The mesh to edit.
	 * @param LODIndex The LOD of the section.
	 * @param SectionIndex The section to edit, as ListSections indexes it.
	 * @param Settings All the settings of the section.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API FSkeletalMeshEditorSectionInfo SetSectionSettings(USkeletalMesh* SkeletalMesh, int32 LODIndex, int32 SectionIndex, const FSkeletalMeshEditorSectionSettings& Settings);

	/**
	 * @param SkeletalMesh The mesh to edit.
	 * @param LODIndex The LOD of the section.
	 * @param SectionIndex The section to edit, as ListSections indexes it.
	 * @param MaterialSlotName The material slot the section uses.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API FSkeletalMeshEditorSectionInfo SetSectionMaterialSlot(USkeletalMesh* SkeletalMesh, int32 LODIndex, int32 SectionIndex, const FString& MaterialSlotName);

	// Material slots

	/** @param SkeletalMesh The mesh to read. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API TArray<FSkeletalMeshEditorMaterialSlotInfo> ListMaterialSlots(USkeletalMesh* SkeletalMesh) const;

	/**
	 * @param SkeletalMesh The mesh to edit.
	 * @param SlotName The name of the new slot, which no other slot of the mesh has.
	 * @param MaterialPath The material of the slot, "/Path/Name". Empty for no material.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API FSkeletalMeshEditorMaterialSlotInfo AddMaterialSlot(USkeletalMesh* SkeletalMesh, const FString& SlotName, const FString& MaterialPath);

	/**
	 * The editable properties of a material slot (its name, material and overlay material), with their values in text.
	 * @param SkeletalMesh The mesh to read.
	 * @param SlotName The slot to read.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API TMap<FString, FString> GetMaterialSlotProperties(USkeletalMesh* SkeletalMesh, const FString& SlotName) const;

	/**
	 * Sets properties GetMaterialSlotProperties lists, all or none.
	 * @param SkeletalMesh The mesh to edit.
	 * @param SlotName The slot to edit.
	 * @param Properties Property name to value, in Unreal text export format, e.g. as GetMaterialSlotProperties returns it.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API FSkeletalMeshEditorMaterialSlotInfo SetMaterialSlotProperties(USkeletalMesh* SkeletalMesh, const FString& SlotName, const TMap<FString, FString>& Properties);

	/**
	 * Removes a material slot. The slots after it move down, and the sections using them follow.
	 * @param SkeletalMesh The mesh to edit.
	 * @param SlotName The slot to remove.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API void RemoveMaterialSlot(USkeletalMesh* SkeletalMesh, const FString& SlotName);

	// Morph targets

	/** @param SkeletalMesh The mesh to read. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API TArray<FSkeletalMeshEditorMorphTargetInfo> ListMorphTargets(USkeletalMesh* SkeletalMesh) const;

	/**
	 * Imports a morph target from a file holding the mesh of the LOD in the shape of the morph target, replacing the
	 * morph target of that name if there is one. Raises if a previous call on the mesh has not completed yet.
	 * @param SkeletalMesh The mesh to edit.
	 * @param LODIndex The LOD the file holds the mesh of.
	 * @param FilePath The file to import, on disk.
	 * @param MorphTargetName The morph target to create or replace.
	 * @return Await it; its Value is the mesh once built.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API USkeletalMeshEditorAsyncResult* ImportMorphTargetFromFile(USkeletalMesh* SkeletalMesh, int32 LODIndex, const FString& FilePath, const FString& MorphTargetName);

	/**
	 * @param SkeletalMesh The mesh to edit.
	 * @param MorphTargetName The morph target to rename.
	 * @param NewName The new name, which no other morph target of the mesh has.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API void RenameMorphTarget(USkeletalMesh* SkeletalMesh, const FString& MorphTargetName, const FString& NewName);

	/**
	 * @param SkeletalMesh The mesh to edit.
	 * @param MorphTargetNames The morph targets to remove.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API void RemoveMorphTargets(USkeletalMesh* SkeletalMesh, const TArray<FString>& MorphTargetNames);

	// Skin weight profiles

	/** @param SkeletalMesh The mesh to read. */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Read"), Category = "Skeletal Mesh Editor")
	UE_API TArray<FSkeletalMeshEditorSkinWeightProfileInfo> ListSkinWeightProfiles(USkeletalMesh* SkeletalMesh) const;

	/**
	 * Imports the skin weights of a LOD into a profile, created if the mesh has none of that name, from a file holding
	 * the mesh of the LOD with other weights. Raises if a previous call on the mesh has not completed yet.
	 * @param SkeletalMesh The mesh to edit.
	 * @param LODIndex The LOD the file holds the mesh of.
	 * @param FilePath The file to import, on disk.
	 * @param ProfileName The profile to import the weights into.
	 * @return Await it; its Value is the mesh once built.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API USkeletalMeshEditorAsyncResult* ImportSkinWeightProfileFromFile(USkeletalMesh* SkeletalMesh, int32 LODIndex, const FString& FilePath, const FString& ProfileName);

	/**
	 * Removes the weights of a profile for one LOD, or the whole profile.
	 * @param SkeletalMesh The mesh to edit.
	 * @param ProfileName The profile to remove the weights of.
	 * @param LODIndex The LOD to remove the weights of, INDEX_NONE for the whole profile.
	 */
	UFUNCTION(meta = (PythonCallable, AICallable, AIAccessMode = "Write"), Category = "Skeletal Mesh Editor")
	UE_API void RemoveSkinWeightProfile(USkeletalMesh* SkeletalMesh, const FString& ProfileName, int32 LODIndex = -1);

private:
	/**
	 * Marks the mesh busy, and completes the result once the work is done and the mesh is built.
	 * @param SkeletalMesh The mesh the work edits.
	 * @param PollWork Unset while the work runs, then an error message, empty on success. Null for work already done.
	 */
	USkeletalMeshEditorAsyncResult* CompleteWhenBuilt(USkeletalMesh* SkeletalMesh, TFunction<TOptional<FString>()> PollWork = {});

	/** Meshes an asynchronous call is editing, which refuse other edits until it completes. */
	TSet<TObjectKey<USkeletalMesh>> BusyMeshes;

	TUniquePtr<UE::Toolset::FToolsetRegistration> ToolsetRegistration;
};

#undef UE_API
