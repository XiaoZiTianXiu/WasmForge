// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DMCMeshGenerationSubsystem.h"

#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Editor.h"
#include "MeshDescriptionToDynamicMesh.h"
#include "Misc/SecureHash.h"
#include "Engine/SkeletalMesh.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(DMCMeshGenerationSubsystem)

namespace UE::DMC
{

uint32 GetDDCHash(USkeletalMesh* InSkeletalMesh)
{
	FSHAHash SHAHash;
	if (InSkeletalMesh)
	{
		const FString DDCKey = InSkeletalMesh->GetDerivedDataKey();
		FSHA1 SHA1;
		SHA1.UpdateWithString(*DDCKey, DDCKey.Len());
		SHA1.Final();
		SHA1.GetHash(SHAHash.Hash);
	}
	return HashCombine(GetTypeHash(InSkeletalMesh), GetTypeHash(SHAHash));
}
	
}

using namespace UE::DMC;
using namespace UE::Geometry;

void UDMCMeshGenerationManager::Shutdown()
{
	SubSkeletalMeshes.Reset();
}

const FGroupSubMeshes& UDMCMeshGenerationManager::GetSubMeshes(USkeletalMesh* InSkeletalMesh, const FName LayerName)
{
	static FGroupSubMeshes Dummy;

	constexpr int32 LOD = 0;
	FMeshDescription* MeshDescription = InSkeletalMesh ? InSkeletalMesh->GetMeshDescription(LOD) : nullptr;
	if (!MeshDescription)
	{
		return Dummy;
	}

	const TAttributesSet<FTriangleID>& TriAttribsSet = MeshDescription->TriangleAttributes();
	if (!TriAttribsSet.template HasAttributeOfType<FName>(LayerName))
	{
		return Dummy;
	}
	
	FSubSkeletalMeshData& Data = SubSkeletalMeshes.FindOrAdd({InSkeletalMesh, LayerName});

	const uint32 Hash = GetDDCHash(InSkeletalMesh);
	if (Data.Hash != Hash)
	{
		FDynamicMesh3 Mesh;
		{
			FMeshDescriptionToDynamicMesh Converter;
			Converter.bTransformVertexColorsLinearToSRGB = false;
			Converter.bVIDsFromNonManifoldMeshDescriptionAttr = true;
			constexpr bool bWantTangents = false;
			Converter.Convert(MeshDescription, Mesh, bWantTangents);
			
			if (FDynamicMeshAttributeSet* Attributes = Mesh.Attributes())
			{
				Attributes->DisableMaterialID();
				Attributes->DisableBones();
				Attributes->RemoveAllSkinWeightsAttributes();
				Attributes->RemoveAllMorphTargetAttributes();
			}
		}
		
		Data.Hash = Hash;
		Data.GroupSubMeshes.Rebuild(InSkeletalMesh, &Mesh, LayerName);
	}
	else
	{
		// check consistency
	}

	return Data.GroupSubMeshes;
}

bool UDMCMeshGenerationSubsystem::bIsShuttingDown = false;

UDMCMeshGenerationSubsystem* UDMCMeshGenerationSubsystem::Get()
{
	if (GEditor && !bIsShuttingDown)
	{
		return GEditor->GetEditorSubsystem<UDMCMeshGenerationSubsystem>();
	}
	return nullptr;
}

void UDMCMeshGenerationSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	bIsShuttingDown = false;
	GenerationManager = NewObject<UDMCMeshGenerationManager>(this);

	if (GEditor)
	{
		GEditor->OnEditorClose().AddUObject(this, &UDMCMeshGenerationSubsystem::OnShutdown);
	}
	FCoreDelegates::OnEnginePreExit.AddUObject(this, &UDMCMeshGenerationSubsystem::OnShutdown);
}

void UDMCMeshGenerationSubsystem::Deinitialize()
{
	if (GEditor)
	{
		GEditor->OnEditorClose().RemoveAll(this);
	}
	FCoreDelegates::OnEnginePreExit.RemoveAll(this);
	bIsShuttingDown = true;

	if (GenerationManager)
	{
		GenerationManager->Shutdown();
		GenerationManager = nullptr;
	}
}

void UDMCMeshGenerationSubsystem::OnShutdown()
{
	bIsShuttingDown = true;
}
