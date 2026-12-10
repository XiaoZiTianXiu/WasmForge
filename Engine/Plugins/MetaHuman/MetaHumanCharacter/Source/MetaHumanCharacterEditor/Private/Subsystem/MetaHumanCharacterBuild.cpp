// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#include "Subsystem/MetaHumanCharacterBuild.h"

#include "Subsystem/MetaHumanCharacterSkelmeshHelper.h"
#include "MetaHumanCharacterEditorLog.h"
#include "MetaHumanCharacter.h"
#include "MetaHumanCharacterTextureSynthesis.h"
#include "Subsystem/MetaHumanCharacterBodyTextureUtils.h"
#include "MetaHumanCharacterSkelMeshUtils.h"
#include "MetaHumanSDKEditor.h"
#include "MetaHumanCharacterPaletteProjectSettings.h"
#include "MetaHumanCharacterPipelineSpecification.h"
#include "MetaHumanInstance.h"
#include "MetaHumanCharacterActorInterface.h"
#include "MetaHumanCharacterAnalytics.h"
#include "MetaHumanCollection.h"
#include "MetaHumanCollectionPipeline.h"
#include "MetaHumanCollectionEditorPipeline.h"
#include "MetaHumanCharacterEditorSubsystem.h"
#include "Verification/MetaHumanCharacterValidation.h"
#include "ProjectUtilities/MetaHumanProjectUtilities.h"

#include "DNA.h"
#include "DNACalibDNAReader.h"
#include "DynamicMeshEditor.h"
#include "DynamicMesh/MeshIndexMappings.h"
#include "Commands/DNACalibSetLODsCommand.h"
#include "Framework/Notifications/NotificationManager.h"
#include "IMessageLogListing.h"
#include "Logging/MessageLog.h"
#include "Logging/StructuredLog.h"
#include "MessageLogModule.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Engine/AssetManager.h"
#include "PackageTools.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "GameFramework/Actor.h"
#include "UObject/GCObjectScopeGuard.h"
#include "UObject/ObjectRedirector.h"
#include "UObject/UObjectHash.h"
#include "UObject/UObjectIterator.h"
#include "Framework/Application/SlateApplication.h"
#include "SkeletalMeshTypes.h"
#include "Rendering/SkeletalMeshModel.h"
#include "TextureSourceDataUtils.h"
#include "TextureImportSettings.h"
#include "LODUtilities.h"
#include "Algo/Transform.h"
#include "Algo/AnyOf.h"
#include "UDynamicMesh.h"
#include "GeometryScript/MeshAssetFunctions.h"
#include "GeometryScript/MeshBasicEditFunctions.h"
#include "GeometryScript/CreateNewAssetUtilityFunctions.h"
#include "GeometryScript/MeshBoneWeightFunctions.h"
#include "Interfaces/ITargetPlatformManagerModule.h"
#include "TextureCompiler.h"
#include "AssetToolsModule.h"
#include "ObjectTools.h"
#include "Misc/MessageDialog.h"
#include "Misc/EngineVersion.h"
#include "MeshDescriptionToDynamicMesh.h"
#include "BlueprintCompilationManager.h"
#include "AssetCompilingManager.h"
#include "LevelSequenceEditorBlueprintLibrary.h"
#include "LevelSequence.h"
#include "MovieSceneSequencePlayer.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialExpression.h"
#include "Materials/MaterialExpressionTextureBase.h"
#include "Materials/MaterialRenderProxy.h"
#include "RenderingThread.h"

#define LOCTEXT_NAMESPACE "MetaHumanCharacterBuild"

namespace UE::MetaHuman::Build
{
	static TSharedPtr<SNotificationItem> ShowNotification(const FText& InMessage, SNotificationItem::ECompletionState InState)
	{
		if (!FSlateApplication::IsInitialized())
		{
			return nullptr;
		}

		FNotificationInfo Info{ InMessage };
		Info.FadeInDuration = 0.1f;
		Info.FadeOutDuration = 3.0f;

		if (InState == SNotificationItem::CS_Pending)
		{
			Info.bFireAndForget = false;
			Info.bUseThrobber = true;
		}
		else
		{
			Info.ExpireDuration = 8.0f;
			Info.bFireAndForget = true;
			Info.bUseThrobber = false;
		}

		Info.bUseSuccessFailIcons = true;
		Info.bUseLargeFont = true;

		TSharedPtr<SNotificationItem> NotificationItem = FSlateNotificationManager::Get().AddNotification(Info);
		NotificationItem->SetCompletionState(InState);

		if (InState != SNotificationItem::CS_Pending)
		{
			NotificationItem->ExpireAndFadeout();
		}

		if (InState == SNotificationItem::ECompletionState::CS_Fail)
		{
			UE_LOGFMT(LogMetaHumanCharacterEditor, Error, "{0}", InMessage.ToString());
		}
		else
		{
			UE_LOGFMT(LogMetaHumanCharacterEditor, Display, "{0}", InMessage.ToString());
		}

		return NotificationItem;
	}

	static UPackage* FindOrCreatePackage(const FString& InAssetRootPath, const FString& InAssetName, UClass* InAssetClass)
	{
		const FString PackagePath = InAssetRootPath / InAssetName;
		return UPackageTools::FindOrCreatePackageForAssetType(FName(*PackagePath), InAssetClass);
	}

	static UObject* CreateNewGeneratedAsset(
		const FString& InAssetRootPath,
		const FString& InAssetName,
		UClass* InAssetClass,
		const UObject* InSourceObject,
		bool bMakePackageTransient)
	{
		UPackage* AssetPackage = bMakePackageTransient ? GetTransientPackage() : FindOrCreatePackage(InAssetRootPath, InAssetName, InAssetClass);

		// Attempt to load an object from this package to see if one already exists
		const FString AssetPath = AssetPackage->GetPathName() + TEXT(".") + InAssetName;
		UObject* ExistingAsset = LoadObject<UObject>(AssetPackage, *AssetPath, nullptr, LOAD_NoWarn);

		// Rename any existing object out of the way
		if (ExistingAsset)
		{
			if (!ExistingAsset->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors))
			{
				return nullptr;
			}
		}

		const EObjectFlags DefaultFlags = bMakePackageTransient ? RF_Transient : (RF_Public | RF_Standalone);

		UObject* NewAsset = nullptr;
		if (InSourceObject)
		{
			check(InSourceObject->GetClass() == InAssetClass);

			NewAsset = DuplicateObject<UObject>(InSourceObject, AssetPackage, *InAssetName);

			NewAsset->ClearFlags(RF_AllFlags);
			NewAsset->SetFlags(DefaultFlags);
		}
		else
		{
			NewAsset = NewObject<UObject>(AssetPackage, InAssetClass, *FPackageName::GetShortName(AssetPackage), DefaultFlags);
		}

		if (!bMakePackageTransient)
		{
			NewAsset->MarkPackageDirty();
		}

		if (!ExistingAsset && !bMakePackageTransient)
		{
			FAssetRegistryModule::AssetCreated(NewAsset);
		}
		return NewAsset;
	}

	static USkeletalMesh* MergeHeadAndBody(
		TNotNull<USkeletalMesh*> InFaceMesh,
		TNotNull<USkeletalMesh*> InBodyMesh,
		UObject* InOuter,
		const FString& InAssetPathAndName,
		ELodUpdateOption InLodUpdateOption,
		UE::MetaHuman::FMergedMeshMapping* OutMeshMapping)
	{
		TArray<TPair<int32, int32>, TFixedAllocator<4>> BodyFaceLodPairing;
		switch (InLodUpdateOption)
		{
			case ELodUpdateOption::LOD0Only:
				BodyFaceLodPairing = 		
				{
					{ 0, 1 },
				};
				break;

			case ELodUpdateOption::LOD1AndHigher:
				BodyFaceLodPairing = 		
				{
					{ 1, 3 },
					{ 2, 5 },
					{ 3, 7 },
				};
				break;

			case ELodUpdateOption::All:
				BodyFaceLodPairing = 		
				{
					{ 0, 1 },
					{ 1, 3 },
					{ 2, 5 },
					{ 3, 7 },
				};
				break;

			default:
				checkNoEntry();
		}
	
		const int32 FaceLODCount = InFaceMesh->GetLODNum();
		const int32 BodyLODCount = InBodyMesh->GetLODNum();

		// Quick check if LOD pairing is applicable
		for (const TPair<int32, int32>& Pair : BodyFaceLodPairing)
		{
			if (Pair.Key >= BodyLODCount || Pair.Value >= FaceLODCount)
			{
				return nullptr;
			}
		}

		// Creates dynamic from a skeletal mesh
		auto SkelMeshToDynamic = [](TNotNull<USkeletalMesh*> SkelMesh, int32 LOD, TArray<FVertexID>* OutVertexMap) -> UDynamicMesh*
			{
				if (!SkelMesh->HasMeshDescription(LOD))
				{
					return nullptr;
				}

				UDynamicMesh* DynamicMesh = NewObject<UDynamicMesh>();

				FDynamicMesh3 NewMesh;
				FMeshDescriptionToDynamicMesh Converter;
				const bool bCopyTangents = true;
				Converter.Convert(SkelMesh->GetMeshDescription(LOD), NewMesh, bCopyTangents);

				DynamicMesh->SetMesh(MoveTemp(NewMesh));

				if (OutVertexMap)
				{
					*OutVertexMap = MoveTemp(Converter.VertIDMap);
				}

				return DynamicMesh;
			};

		// Use body skeleton as target skeleton
		USkeleton* TargetSkeleton = InBodyMesh->GetSkeleton();

		// List of merged dynamic meshes per LOD
		TArray<UDynamicMesh*> MergedLODs;

		TArray<TArray<FVertexID>> BodyDynamicToMeshDescVertexMap;
		TArray<TArray<FVertexID>> FaceDynamicToMeshDescVertexMap;
		if (OutMeshMapping)
		{
			const int32 NumOriginalBodyLODs = 4;
			const int32 NumOriginalFaceLODs = 8;
			OutMeshMapping->InitFromBodyFaceLODPairing(BodyFaceLodPairing, NumOriginalBodyLODs, NumOriginalFaceLODs);

			BodyDynamicToMeshDescVertexMap.Empty(BodyFaceLodPairing.Num());
			BodyDynamicToMeshDescVertexMap.AddDefaulted(BodyFaceLodPairing.Num());

			FaceDynamicToMeshDescVertexMap.Empty(BodyFaceLodPairing.Num());
			FaceDynamicToMeshDescVertexMap.AddDefaulted(BodyFaceLodPairing.Num());
		}

		// Create merged dynamic mesh for each face - body LOD pair
		for (int32 LODPairIndex = 0; LODPairIndex < BodyFaceLodPairing.Num(); LODPairIndex++)
		{
			const TPair<int32, int32>& Pair = BodyFaceLodPairing[LODPairIndex];

			// Body mesh for this LOD
			UDynamicMesh* BodyMeshLOD = SkelMeshToDynamic(InBodyMesh, Pair.Key, OutMeshMapping ? &BodyDynamicToMeshDescVertexMap[LODPairIndex] : nullptr);

			if (!BodyMeshLOD)
			{
				return nullptr;
			}
			
			// Face mesh for this LOD
			UDynamicMesh* FaceMeshLOD = SkelMeshToDynamic(InFaceMesh, Pair.Value, OutMeshMapping ? &FaceDynamicToMeshDescVertexMap[LODPairIndex] : nullptr);

			if (!FaceMeshLOD)
			{
				return nullptr;
			}

			// Find face to body mapping
			TArray<FGeometryScriptBoneInfo> FaceBonesInfo;
			UGeometryScriptLibrary_MeshBoneWeightFunctions::GetAllBonesInfo(FaceMeshLOD, FaceBonesInfo);

			TArray<FGeometryScriptBoneInfo> BodyBonesInfo;
			UGeometryScriptLibrary_MeshBoneWeightFunctions::GetAllBonesInfo(BodyMeshLOD, BodyBonesInfo);
			
			TArray<int32> FaceBonesToBodyBonesMap;
			FaceBonesToBodyBonesMap.AddUninitialized(FaceBonesInfo.Num());
			for (int32 FaceBoneIndex = 0; FaceBoneIndex < FaceBonesInfo.Num(); ++FaceBoneIndex)
			{
				const FName FaceBoneName = FaceBonesInfo[FaceBoneIndex].Name;
				const FGeometryScriptBoneInfo* BodyBoneInfo = BodyBonesInfo.FindByPredicate([FaceBoneName](const FGeometryScriptBoneInfo& BoneInfo)
					{
						return BoneInfo.Name == FaceBoneName;
					});
				if (BodyBoneInfo)
				{
					FaceBonesToBodyBonesMap[FaceBoneIndex] = BodyBoneInfo->Index;
				}
				else
				{
					FaceBonesToBodyBonesMap[FaceBoneIndex] = -1;
					if (FaceBonesInfo[FaceBoneIndex].ParentIndex < 0)
					{
						// root joint of face needs to map to the body
						return nullptr;
					}
				}
			}

			for (int32 FaceBoneIndex = 0; FaceBoneIndex < FaceBonesInfo.Num(); ++FaceBoneIndex)
			{
				int32 MappedFaceBoneIndex = FaceBoneIndex;
				while (FaceBonesToBodyBonesMap[MappedFaceBoneIndex] < 0)
				{
					MappedFaceBoneIndex = FaceBonesInfo[MappedFaceBoneIndex].ParentIndex;
				}
				FaceBonesToBodyBonesMap[FaceBoneIndex] = FaceBonesToBodyBonesMap[MappedFaceBoneIndex];
			}
			
			// set face skinning
			for (int32 VertexID = 0; VertexID < FaceMeshLOD->GetMeshRef().VertexCount(); ++VertexID)
			{
				TArray<FGeometryScriptBoneWeight> FaceBoneWeights;
				bool bHasValidBoneWeights;
				UGeometryScriptLibrary_MeshBoneWeightFunctions::GetVertexBoneWeights(FaceMeshLOD, VertexID, FaceBoneWeights, bHasValidBoneWeights);
				if (bHasValidBoneWeights)
				{
					TArray<FGeometryScriptBoneWeight> NewFaceBoneWeights;
					for (int32 Idx = 0; Idx < FaceBoneWeights.Num(); ++Idx)
					{
						const FGeometryScriptBoneWeight& FaceBoneWeight = FaceBoneWeights[Idx];
						int32 BoneIndex = FaceBonesToBodyBonesMap[FaceBoneWeight.BoneIndex];
						bool Found = false;
						for (int32 NewIdx = 0; NewIdx < NewFaceBoneWeights.Num(); ++NewIdx)
						{
							if (NewFaceBoneWeights[NewIdx].BoneIndex == BoneIndex)
							{
								NewFaceBoneWeights[NewIdx].Weight += FaceBoneWeight.Weight;
								Found = true;
							}
						}
						if (!Found)
						{
							NewFaceBoneWeights.Add(FGeometryScriptBoneWeight(BoneIndex, FaceBoneWeight.Weight));
						}
					}
					if (NewFaceBoneWeights.Num() > 0)
					{
						bool bIsValidVertexID;
						UGeometryScriptLibrary_MeshBoneWeightFunctions::SetVertexBoneWeights(FaceMeshLOD, VertexID, NewFaceBoneWeights, bIsValidVertexID);
					}
				}
			}

			// Remove joints from the face mesh
			FaceMeshLOD = UGeometryScriptLibrary_MeshBoneWeightFunctions::DiscardBonesFromMesh(FaceMeshLOD);

			// Append the face onto the body mesh. Overlapping verts will not be combined.
			UE::Geometry::FMeshIndexMappings FaceMeshToMergedMeshMappings;
			BodyMeshLOD->EditMesh([&FaceMeshLOD, &FaceMeshToMergedMeshMappings](FDynamicMesh3& BodyMeshLOD)
			{
				FaceMeshLOD->ProcessMesh([&BodyMeshLOD, &FaceMeshToMergedMeshMappings](const FDynamicMesh3& FaceMeshLOD)
				{
					FGeometryScriptAppendMeshOptions AppendOptions;
					AppendOptions.UpdateAttributesForCombineMode(BodyMeshLOD, FaceMeshLOD);

					UE::Geometry::FDynamicMeshEditor Editor(&BodyMeshLOD);
					Editor.AppendMesh(&FaceMeshLOD, FaceMeshToMergedMeshMappings);
				});
			});

			// Generate mappings from the original face and body mesh verts to the merged mesh verts
			if (OutMeshMapping)
			{
				// Body
				{
					const int32 NumBodyMeshDescVerts = InBodyMesh->GetMeshDescription(Pair.Key)->Vertices().Num();
					TArray<FVertexID>& OriginalMeshToMergedMesh = OutMeshMapping->BodyVertexMap.OriginalLODVertexMap[Pair.Key].OriginalMeshToMergedMesh;
					OriginalMeshToMergedMesh.Empty(NumBodyMeshDescVerts);
					OriginalMeshToMergedMesh.AddZeroed(NumBodyMeshDescVerts);

					for (int32 DynamicVertIndex = 0; DynamicVertIndex < BodyDynamicToMeshDescVertexMap[LODPairIndex].Num(); DynamicVertIndex++)
					{
						const FVertexID MeshDescVertexID = BodyDynamicToMeshDescVertexMap[LODPairIndex][DynamicVertIndex];
						ensure(MeshDescVertexID.GetValue() < NumBodyMeshDescVerts);
						OriginalMeshToMergedMesh[MeshDescVertexID.GetValue()] = DynamicVertIndex;
					}
				}

				// Face
				{
					const int32 NumFaceMeshDescVerts = InFaceMesh->GetMeshDescription(Pair.Value)->Vertices().Num();
					TArray<FVertexID>& OriginalMeshToMergedMesh = OutMeshMapping->FaceVertexMap.OriginalLODVertexMap[Pair.Value].OriginalMeshToMergedMesh;
					OriginalMeshToMergedMesh.Empty(NumFaceMeshDescVerts);
					OriginalMeshToMergedMesh.AddZeroed(NumFaceMeshDescVerts);

					for (const TPair<int32, int32>& MergedMeshToFaceMeshPair : FaceMeshToMergedMeshMappings.GetVertexMap().GetReverseMap())
					{
						const int32 FaceDynamicVertIndex = MergedMeshToFaceMeshPair.Value;
						const FVertexID MeshDescVertexID = FaceDynamicToMeshDescVertexMap[LODPairIndex][FaceDynamicVertIndex];
						ensure(MeshDescVertexID.GetValue() < NumFaceMeshDescVerts);
						OriginalMeshToMergedMesh[MeshDescVertexID.GetValue()] = MergedMeshToFaceMeshPair.Key;
					}
				}
			}

			MergedLODs.Add(BodyMeshLOD);
		}

		// Resulting skel mesh
		USkeletalMesh* MergedSkelMesh = nullptr;

		FString AssetPathAndName = InAssetPathAndName;

		// Generate unique path for the skeletal mesh, if not already provided
		if (!InOuter && AssetPathAndName.IsEmpty())
		{
			EGeometryScriptOutcomePins Result;
			FGeometryScriptUniqueAssetNameOptions Options;
			FString UniqueAssetName;

			UGeometryScriptLibrary_CreateNewAssetFunctions::CreateUniqueNewAssetPathName(
				FPackageName::GetLongPackagePath(InBodyMesh->GetPathName()),
				TEXT("CombinedSkelMesh"),
				AssetPathAndName,
				UniqueAssetName,
				Options,
				Result);

			if (Result != EGeometryScriptOutcomePins::Success)
			{
				return nullptr;
			}
		}

		// Create skel mesh asset
		{
			FGeometryScriptCreateNewSkeletalMeshAssetOptions Options;
			Options.bUseOriginalVertexOrder = true;
			Options.bUseMeshBoneProportions = true;

			EGeometryScriptOutcomePins Result;

			if (AssetPathAndName.IsEmpty())
			{
				MergedSkelMesh = UE::MetaHuman::Build::CreateNewIncompleteSkeletalIncludingMeshDescriptions(
					InOuter,
					MergedLODs,
					TargetSkeleton,
					Options,
					Result);
			}
			else
			{
				MergedSkelMesh = UGeometryScriptLibrary_CreateNewAssetFunctions::CreateNewSkeletalMeshAssetFromMeshLODs(
					MergedLODs,
					TargetSkeleton,
					AssetPathAndName,
					Options,
					Result);
			}

			if (Result != EGeometryScriptOutcomePins::Success)
			{
				return nullptr;
			}
		}

		// TODO: We need any material on the skel mesh to avoid raising exceptions, so this will suffice for now.
		MergedSkelMesh->SetMaterials(InBodyMesh->GetMaterials());

		return MergedSkelMesh;
	}

	static bool ConfirmUpdateCommonAssets(const FString& InQuixelMetaHumans, const FString& InOldMetaHumans)
	{
		// Nothing to warn about
		if (InQuixelMetaHumans.IsEmpty() && InOldMetaHumans.IsEmpty())
		{
			return true;
		}

		FText Message;

		if (!InQuixelMetaHumans.IsEmpty() && InOldMetaHumans.IsEmpty())
		{
			// Quixel-only
			Message = FText::Format(
				LOCTEXT("MetaHumanCommonAssetsWarning_QuixelOnly",
					"You’re about to overwrite MetaHuman Common assets that were imported via Quixel Bridge.\n"
					"This may break functionality for these MetaHumans:\n\n{0}\n\nDo you want to continue?"),
				FText::FromString(InQuixelMetaHumans));
		}
		else if (InQuixelMetaHumans.IsEmpty() && !InOldMetaHumans.IsEmpty())
		{
			// Old-only
			Message = FText::Format(
				LOCTEXT("MetaHumanCommonAssetsWarning_OldOnly",
					"The following MetaHumans were assembled with a previous Unreal Engine version.\n"
					"Any manual changes to their Common assets will be lost:\n\n{0}\n\nDo you want to continue?"),
				FText::FromString(InOldMetaHumans));
		}
		else
		{
			// Both Quixel + Old
			Message = FText::Format(
				LOCTEXT("MetaHumanCommonAssetsWarning_BothFinal",
					"You’re about to update MetaHuman Common assets. This will:\n"
					"Potentially break functionality for MetaHumans imported via Quixel Bridge\n"
					"Overwrite manual changes for MetaHumans assembled with a previous engine version\n\n"
					"Quixel (Bridge) MetaHumans:\n{0}\n\n"
					"Old-version MetaHumans:\n{1}\n\n"
					"Do you want to continue?"),
				FText::FromString(InQuixelMetaHumans),
				FText::FromString(InOldMetaHumans));
		}

		const EAppReturnType::Type Result = FMessageDialog::Open(EAppMsgType::OkCancel, Message);
		return Result == EAppReturnType::Ok;
	}

	static bool ConfirmUpdateCommonAssets(const FString& InCommonAssetsPath)
	{
		const FText Message = FText::Format(
			LOCTEXT("MetaHumanCommonFolderOverwriteWarning",
				"The assembly is about to write over assets in the MetaHuman Common folder.\n"
				"This may affect MetaHumans that depend on these assets:\n\n{0}\n\nDo you want to continue?"),
			FText::FromString(InCommonAssetsPath));

		const EAppReturnType::Type Result = FMessageDialog::Open(EAppMsgType::OkCancel, Message);
		return Result == EAppReturnType::Ok;
	}

	// Check if the pipeline is about to overwrite pre 5.6 MH Common assets in the given 
	static bool ShouldWriteInTargetFolders(const FString& InRootPath, const FString& InCommonAssetsPath)
	{
		const FString DefaultCommonDirectory = TEXT("/Game/MetaHumans/Common");
		const FString PathToMHCommonSkeleton = InCommonAssetsPath / TEXT("Female/Medium/NormalWeight/Body/metahuman_base_skel.metahuman_base_skel");
		const UObject* CommonSkeletonAsset = LoadObject<UObject>(nullptr, *PathToMHCommonSkeleton, nullptr, LOAD_NoWarn);
		if (!CommonSkeletonAsset)
		{
			return true;
		}

		if (FMetaHumanCharacterEditorBuild::MetaHumanAssetMetadataVersionIsCompatible(TNotNull<const UObject*>(CommonSkeletonAsset)))
		{
			return true;
		}
		// If MHAssetVersion is not compatible and InCommonAssetsPath is not default as well, prompt user before updating non-default common assets
		else if (InCommonAssetsPath != DefaultCommonDirectory)
		{
			return ConfirmUpdateCommonAssets(InCommonAssetsPath);
		}

		// Get all MetaHumans installed in the target folders
		const TArray<FInstalledMetaHuman> DefaultInstalledMetaHumans = FMetaHumanProjectUtilities::GetInstalledMetaHumans();
		if (!DefaultInstalledMetaHumans.IsEmpty())
		{
			FString OldMetaHumans, QuixelMetaHumans;
			for (const FInstalledMetaHuman& InstalledMH : DefaultInstalledMetaHumans)
			{
				if (const UObject* Asset = LoadObject<UObject>(nullptr, *InstalledMH.GetRootAsset(), nullptr, LOAD_Quiet | LOAD_EditorOnly))
				{
					if (InstalledMH.GetCommonAssetPath() == InCommonAssetsPath)
					{
						FMetaHumanAssetVersion AssetVersion = FMetaHumanCharacterEditorBuild::GetMetaHumanAssetVersion(Asset);
						if (AssetVersion < FMetaHumanCharacterEditorBuild::GetFirstMetaHumanCompatibleVersion())
						{
							QuixelMetaHumans += InstalledMH.GetRootPackage().ToString() + TEXT("\n");
						}
						else
						{
							OldMetaHumans += InstalledMH.GetRootPackage().ToString() + TEXT("\n");
						}
					}
				}
			}

			return ConfirmUpdateCommonAssets(QuixelMetaHumans, OldMetaHumans);
		}

		return true;
	}

	// MH-16474: Validate the target package handed back by UPackageTools::FindOrCreatePackageForAssetType
	// before duplicating into it. Two things can go wrong:
	//
	//   1. ON-DISK CLASS MISMATCH (fatal). When an on-disk asset of a different class already
	//      occupies the requested path, FindOrCreatePackageForAssetType silently falls back to a
	//      unique-name package (e.g. /Common/.../Foo_1). That breaks downstream references which
	//      expect the asset at the original path, so we log an error and tell the caller to bail
	//      (same behaviour as the in-memory class-mismatch guard).
	//
	//   2. ORPHAN IN PACKAGE (warning). A top-level asset whose name doesn't match the package
	//      path — typically left behind by a prior rename done with REN_DontCreateRedirectors.
	//      DuplicateObject won't conflict on a differently-named object, so we proceed; but we
	//      surface a warning so the user can clean up manually before the package ends up with
	//      two same-class assets, one of which is no longer referenced.
	//
	//      Filters: IsAsset() + RF_Standalone exclude CDOs, generated classes, ubergraph methods
	//      and other inner sub-objects that legitimately share the package with their primary
	//      asset (especially Blueprints).
	//
	// Returns true if the target package is valid to duplicate into, false if the caller must
	// bail out.
	static bool CheckValidDependencyPackage(const UObject* DependencyAsset, const UPackage* TargetPackage, const FString& AssetPackagePath)
	{
		// (1) On-disk class mismatch — FindOrCreatePackageForAssetType returned a different
		// package than we asked for. Look up the conflicting class for the error message.
		if (TargetPackage->GetName() != AssetPackagePath)
		{
			FString ExistingClassName = TEXT("Unknown");
			IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();
			TArray<FAssetData> ExistingAssets;
			AssetRegistry.GetAssetsByPackageName(FName{ AssetPackagePath }, ExistingAssets, /*bIncludeOnlyOnDiskAssets=*/true);
			if (ExistingAssets.Num() > 0)
			{
				ExistingClassName = ExistingAssets[0].AssetClassPath.ToString();
			}

			FMessageLog(UE::MetaHuman::MessageLogName).Error(
				FText::Format(
					LOCTEXT("DuplicateDependencyClassMismatchOnDisk", "Cannot copy Common asset '{0}' an incompatible asset of type '{1}' already exists at the target location. Remove or rename the conflicting asset and try again."),
					FText::FromString(DependencyAsset->GetName()),
					FText::FromString(ExistingClassName)));

			return false;
		}

		// (2) Orphan asset already in the package — warn and continue.
		const FName ExpectedName = DependencyAsset->GetFName();
		ForEachObjectWithOuter(const_cast<UPackage*>(TargetPackage),
			[TargetPackage, ExpectedName](UObject* InObject)
			{
				if (InObject->IsAsset()
					&& InObject->HasAnyFlags(RF_Standalone)
					&& !InObject->IsA<UObjectRedirector>()
					&& InObject->GetFName() != ExpectedName)
				{
					FMessageLog(UE::MetaHuman::MessageLogName).Warning(
						FText::Format(
							LOCTEXT("DuplicateDependencyOrphanInPackage", "Common asset target package '{0}' contains an orphan asset '{1}' of type '{2}' that does not match the package path. Continuing assembly may leave the package in an inconsistent state. Consider removing or renaming the orphan asset."),
							FText::FromString(TargetPackage->GetName()),
							FText::FromString(InObject->GetName()),
							FText::FromString(InObject->GetClass()->GetName())));
				}
			},
			EGetObjectsFlags::None);

		return true;
	}
}

namespace UE::MetaHuman
{
	void FMergedMeshMapping::InitFromBodyFaceLODPairing(TConstArrayView<TPair<int32, int32>> BodyFaceLODPairing, int32 NumOriginalBodyLODs, int32 NumOriginalFaceLODs)
	{
		BodyVertexMap.OriginalLODVertexMap.Empty(NumOriginalBodyLODs);
		BodyVertexMap.OriginalLODVertexMap.AddDefaulted(NumOriginalBodyLODs);

		FaceVertexMap.OriginalLODVertexMap.Empty(NumOriginalFaceLODs);
		FaceVertexMap.OriginalLODVertexMap.AddDefaulted(NumOriginalFaceLODs);

		int32 MergedMeshLODIndex = 0;
		for (const TPair<int32, int32>& Pair : BodyFaceLODPairing)
		{
			BodyVertexMap.OriginalLODVertexMap[Pair.Key].MergedMeshLODIndex = MergedMeshLODIndex;
			FaceVertexMap.OriginalLODVertexMap[Pair.Value].MergedMeshLODIndex = MergedMeshLODIndex;

			MergedMeshLODIndex++;
		}
	}
}

IMetaHumanCharacterBuildExtender::~IMetaHumanCharacterBuildExtender() {}
const FName IMetaHumanCharacterBuildExtender::FeatureName(TEXT("MetaHumanCharacterBuildExtender"));
TSet<FString> IMetaHumanCharacterBuildExtender::GetMountPoints() const { return {}; }
TSet<FName> IMetaHumanCharacterBuildExtender::GetPackageRootsToCopyFrom() const { return {}; }
TArray<FName> IMetaHumanCharacterBuildExtender::GetAnimationSystemOptions() const { return {}; }
bool IMetaHumanCharacterBuildExtender::IsUEFN() const { return false; }
const TSoftClassPtr<UMetaHumanCollectionPipeline> IMetaHumanCharacterBuildExtender::GetOverwritePipeline(EMetaHumanDefaultPipelineType InPipelineType, EMetaHumanQualityLevel InQualityLevel) { return {}; }
void IMetaHumanCharacterBuildExtender::SetCommonPath(const FString& InCommonFolderPath) {}
TArray<UObject*>IMetaHumanCharacterBuildExtender:: GetRootObjects(const FMetaHumanCharacterEditorBuildParameters& BuildParameters) const { return {}; }
void IMetaHumanCharacterBuildExtender::PostDuplicateDependencies(const FString& AssetBuildPath, TNotNull<UMetaHumanInstance*> CharacterInstance) {}

void FMetaHumanCharacterEditorBuild::CollectUObjectReferencesFromStruct(const UStruct* StructType, const void* StructPtr, TArray<UObject*>& OutObjects)
{
	if (StructType == nullptr || StructPtr == nullptr)
	{
		return;
	}

	for (TFieldIterator<FProperty> PropIt(StructType/*, EFieldIteratorFlags::IncludeSuper*/); PropIt; ++PropIt)
	{
		FProperty* Property = *PropIt;
		if (Property == nullptr)
		{
			continue;
		}

		// UObject property
		if (FObjectProperty* ObjProp = CastField<FObjectProperty>(Property))
		{
			if (UObject* Obj = ObjProp->GetObjectPropertyValue_InContainer(StructPtr))
			{
				OutObjects.Add(Obj);
			}
		}
		// Soft object ptr
		else if (FSoftObjectProperty* SoftObjectProp = CastField<FSoftObjectProperty>(Property))
		{
			const FSoftObjectPtr& SoftObjectRef = SoftObjectProp->GetPropertyValue_InContainer(StructPtr);
			if (UObject* Obj = SoftObjectRef.LoadSynchronous())
			{
				OutObjects.Add(Obj);
			}
		}
		// Inlined struct
		else if (FStructProperty* StructProp = CastField<FStructProperty>(Property))
		{
			const void* InnerStructPtr = StructProp->ContainerPtrToValuePtr<void>(StructPtr);
			CollectUObjectReferencesFromStruct(StructProp->Struct, InnerStructPtr, OutObjects);
		}
		// Array property
		else if (FArrayProperty* ArrayProp = CastField<FArrayProperty>(Property))
		{
			FScriptArrayHelper Helper(ArrayProp, ArrayProp->ContainerPtrToValuePtr<void>(StructPtr));

			if (FObjectProperty* InnerObj = CastField<FObjectProperty>(ArrayProp->Inner))
			{
				for (int32 i = 0; i < Helper.Num(); ++i)
				{
					if (Helper.IsValidIndex(i))
					{
						if (UObject* Obj = InnerObj->GetObjectPropertyValue(Helper.GetRawPtr(i)))
						{
							OutObjects.Add(Obj);
						}
					}
				}
			}
			else if (FSoftObjectProperty* InnerSoft = CastField<FSoftObjectProperty>(ArrayProp->Inner))
			{
				for (int32 i = 0; i < Helper.Num(); ++i)
				{
					if (Helper.IsValidIndex(i))
					{
						const FSoftObjectPtr& SoftObjectRef = InnerSoft->GetPropertyValue(Helper.GetRawPtr(i));
						if (UObject* Obj = SoftObjectRef.LoadSynchronous())
						{
							OutObjects.Add(Obj);
						}
					}
				}
			}
			else if (FStructProperty* InnerStruct = CastField<FStructProperty>(ArrayProp->Inner))
			{
				for (int32 i = 0; i < Helper.Num(); ++i)
				{
					if (Helper.IsValidIndex(i))
					{
						void* ElemPtr = Helper.GetRawPtr(i);
						CollectUObjectReferencesFromStruct(InnerStruct->Struct, ElemPtr, OutObjects);
					}
				}
			}
		}
		// TMap property
		else if (FMapProperty* MapProp = CastField<FMapProperty>(Property))
		{
			// Only check for values of UObjects for simplicity

			FScriptMapHelper Helper(MapProp, MapProp->ContainerPtrToValuePtr<void>(StructPtr));

			//FProperty* KeyProp = MapProp->KeyProp;
			FProperty* ValueProp = MapProp->ValueProp;

			if (FObjectProperty* ObjValue = CastField<FObjectProperty>(ValueProp))
			{
				for (FScriptMapHelper::FIterator It(Helper); It; ++It)
				{
					if (UObject* ValObj = ObjValue->GetObjectPropertyValue(Helper.GetValuePtr(It)))
					{
						OutObjects.Add(ValObj);
					}
				}
			}
		}
	}
}

void FMetaHumanCharacterEditorBuild::CollectDependencies(const TArray<UObject*>& InRootObjects, const TSet<FString>& InAllowedMountPoints, TSet<UObject*>& OutDependencies)
{
	// Helper archive to walk through all object dependencies
	// Based on the implementation FPackageReferenceFinder & FImportExportCollector
	struct FObjectDependencyFinder : public FArchiveUObject
	{
		FObjectDependencyFinder(const TSet<FString>& InAllowedMountPoints)
			: AllowedMountPoints(InAllowedMountPoints)
		{
			// Skip transient references, as these won't be duplicated.
			SetIsPersistent(true);

			// Serialization code should write to this archive rather than read from it
			SetIsSaving(true);

			// Serialize all properties, even ones that are the same as their defaults
			ArNoDelta = true;

			// Signal to custom serialize functions that we're only interested in object references.
			// This allows them to skip potentially time consuming serialization of other data.
			ArIsObjectReferenceCollector = true;

			// Bulk data never contains object references, so it can safely be skipped.
			ArShouldSkipBulkData = true;

			// We only want to find dependencies that will still be referenced after the object is 
			// duplicated.
			//
			// DuplicateTransient references are not copied during duplication, so any objects that 
			// are only referenced by DuplicateTransient properties would end up unreferenced after
			// being copied.
			//
			// Setting PPF_Duplicate here prevents the archive from following DuplicateTransient
			// references, so they won't be reported as dependencies.
			ArPortFlags = PPF_Duplicate;
		}

		virtual FArchive& operator<<(UObject*& ObjRef) override
		{
			if (IsValidObject(ObjRef))
			{
				References.Add(ObjRef);
			}

			return *this;
		}

		virtual FArchive& operator<<(FSoftObjectPath& Value) override
		{
			if (AllowedMountPoints.Contains(FPackageName::GetPackageMountPoint(Value.GetLongPackageName()).ToString()))
			{
				if (UObject* Obj = Value.TryLoad())
				{
					if (IsValidObject(Obj))
					{
						References.Add(Obj);
					}
				}
			}

			return *this;
		}

		bool IsValidObject(const UObject* InObject)
		{
			return	InObject != nullptr 
				&& InObject->GetPackage() != nullptr
				&& AllowedMountPoints.Contains(FPackageName::GetPackageMountPoint(InObject->GetPackage()->GetName()).ToString())
				//&& !InObject->HasAnyFlags(RF_Transient | RF_ClassDefaultObject)
					;
		}

		TArray<UObject*> References;
		const TSet<FString>& AllowedMountPoints;
	};

	// Do not follow references outside the following packages
	// The intention here is to identify newly assembled and plugin assets that potentially need to be duplicated
	TSet<FString> AllowedMountPoints;
	AllowedMountPoints.Add(UE_PLUGIN_NAME);
	AllowedMountPoints.Add(TEXT("Game"));
	AllowedMountPoints.Append(InAllowedMountPoints);
	
	if (IModularFeatures::Get().IsModularFeatureAvailable(IMetaHumanCharacterBuildExtender::FeatureName))
	{
		TArray<IMetaHumanCharacterBuildExtender*> Extenders = IModularFeatures::Get().GetModularFeatureImplementations<IMetaHumanCharacterBuildExtender>(IMetaHumanCharacterBuildExtender::FeatureName);
		for (IMetaHumanCharacterBuildExtender* Extender : Extenders)
		{
			AllowedMountPoints.Append(Extender->GetMountPoints());
		}
	}

	// Initialize with the root object
	TArray<UObject*> PendingRefs;
	PendingRefs.Append(InRootObjects);

	// Keep track of all visited objects
	TSet<UObject*> RefsProcessed;

	// Iterate on all referenced objects recursively
	while (PendingRefs.Num())
	{
		UObject* Iter = PendingRefs.Pop();
		RefsProcessed.Add(Iter);

		FObjectDependencyFinder DependencyFinder(AllowedMountPoints);
		Iter->Serialize(DependencyFinder);
		for (UObject* Obj : DependencyFinder.References)
		{
			if (!RefsProcessed.Contains(Obj))
			{
				PendingRefs.Add(Obj);

				UObject* Outermost = Obj->GetOutermostObject();

				// Track only the outers
				//
				// BPGCs are explicitly excluded, because only the corresponding blueprints 
				// should be moved, duplicated, etc. The blueprints will handle updating their
				// generated classes themselves.
				if (Outermost 
					&& !Outermost->IsA<UBlueprintGeneratedClass>()
					&& !Outermost->HasAnyFlags(RF_ClassDefaultObject))
				{
					OutDependencies.Add(Outermost);
				}
			}
		}
	}
}

UE::MetaHuman::FMetaHumanAssetVersion FMetaHumanCharacterEditorBuild::GetMetaHumanAssetVersion(TNotNull<const UObject*> InAsset)
{
	if (const TMap<FName, FString>* Metadata = FMetaData::GetMapForObject(InAsset))
	{
		if (const FString* AssetMetaHumanVersionStr = Metadata->Find(TEXT("MHAssetVersion")))
		{
			return UE::MetaHuman::FMetaHumanAssetVersion(*AssetMetaHumanVersionStr);
		}
	}

	return UE::MetaHuman::FMetaHumanAssetVersion(0, 0);
}

UE::MetaHuman::FMetaHumanAssetVersion FMetaHumanCharacterEditorBuild::GetMetaHumanAssetVersion()
{
	return UE::MetaHuman::FMetaHumanAssetVersion(FEngineVersion::Current().GetMajor(), FEngineVersion::Current().GetMinor());
}

UE::MetaHuman::FMetaHumanAssetVersion FMetaHumanCharacterEditorBuild::GetCurrentMetaHumanAssetVersion()
{
	return UE::MetaHuman::FMetaHumanAssetVersion(FEngineVersion::Current().GetMajor(), FEngineVersion::Current().GetMinor());
}

METAHUMANCHARACTEREDITOR_API UE::MetaHuman::FMetaHumanAssetVersion FMetaHumanCharacterEditorBuild::GetFirstMetaHumanCompatibleVersion()
{
	static constexpr const TCHAR* FirstEngineVersion = TEXT("5.6");
	return UE::MetaHuman::FMetaHumanAssetVersion(FirstEngineVersion);
}

bool FMetaHumanCharacterEditorBuild::MetaHumanAssetMetadataVersionIsCompatible(TNotNull<const UObject*> InAsset)
{
	const UE::MetaHuman::FMetaHumanAssetVersion CurrentMetaHumanAssetVersion = FMetaHumanCharacterEditorBuild::GetCurrentMetaHumanAssetVersion();
	const FName VersionTag("MHAssetVersion");
	if (const TMap<FName, FString>* Metadata = FMetaData::GetMapForObject(InAsset))
	{
		if (const FString* AssetMetaHumanVersionStr = Metadata->Find(VersionTag))
		{
			UE::MetaHuman::FMetaHumanAssetVersion AssetMetaHumanVersion(*AssetMetaHumanVersionStr);
			if (AssetMetaHumanVersion >= CurrentMetaHumanAssetVersion)
			{
				return true;
			}
		}
	}

	return false;
}

void FMetaHumanCharacterEditorBuild::SetMetaHumanVersionMetadata(TNotNull<UObject*> InObject)
{
	TNotNull<UPackage*> DestPackage = InObject->GetPackage();
	FMetaData& DestMetadata = DestPackage->GetMetaData();

	const FName VersionTag("MHAssetVersion");
	const UE::MetaHuman::FMetaHumanAssetVersion VersionValue = FMetaHumanCharacterEditorBuild::GetCurrentMetaHumanAssetVersion();
	DestMetadata.SetValue(InObject, VersionTag, *(VersionValue.AsString()));
}

bool FMetaHumanCharacterEditorBuild::DuplicateDepedenciesToNewRoot(
	const TSet<UObject*>& InDependencies, 
	const FString& InDependencyRootPath, 
	TSet<UObject*>& InOutObjectsToReplaceWithin, 
	TMap<UObject*, UObject*>& OutDuplicatedDependencies,
	TFunction<bool(const UObject*)> InIsAssetSupported)
{
	IAssetRegistry& AssetRegistry = IAssetRegistry::GetChecked();

	FScopedSlowTask DuplicatingDependenciesSlowTask{ InDependencies.Num() * 2.0f, LOCTEXT("DuplicatingDependenciesTask", "Duplicating Dependencies") };
	DuplicatingDependenciesSlowTask.MakeDialog();

	TArray<TStrongObjectPtr<UObject>> NewAssets;

	// Collect parent materials whose child MIs need cleanup
	TArray<UMaterialInterface*> MaterialParentsForChildCleanup;

	// Perform the duplication of each collected dependency
	for (UObject* DependencyAsset : InDependencies)
	{
		if (!InIsAssetSupported(DependencyAsset))
		{
			// If the asset is not supported by the pipeline, set the duplicated dependency to nullptr so any references to it can be updated
			OutDuplicatedDependencies.Emplace(DependencyAsset, nullptr);

			continue;
		}

		DuplicatingDependenciesSlowTask.EnterProgressFrame(1.0f, FText::Format(LOCTEXT("DuplicatingDependency", "Duplicating '{0}'"), FText::FromName(DependencyAsset->GetFName())));

		FString RelativePath;
		const FString PackageRoot = FPackageName::SplitPackageNameRoot(DependencyAsset->GetPackage()->GetFName(), &RelativePath);

		// Build the path to the destination package
		const FString AssetPackagePath = InDependencyRootPath / RelativePath;

		UPackage* TargetPackage = UPackageTools::FindOrCreatePackageForAssetType(FName{ AssetPackagePath }, DependencyAsset->GetClass());
		if (!UE::MetaHuman::Build::CheckValidDependencyPackage(DependencyAsset, TargetPackage, AssetPackagePath))
		{
			return false;
		}

		if (UObject* FoundObject = FindObject<UObject>(TargetPackage, *DependencyAsset->GetName()))
		{
			// MH-16474: Bail out if the existing asset is a fundamentally incompatible class.
			if (!FoundObject->IsA(DependencyAsset->GetClass()) && !DependencyAsset->IsA(FoundObject->GetClass()))
			{
				FMessageLog(UE::MetaHuman::MessageLogName).Error(
					FText::Format(
						LOCTEXT("DuplicateDependencyClassMismatch", "Cannot copy Common asset '{0}' an incompatible asset of type '{1}' "
							"already exists at the target location. Remove or rename the conflicting asset and try again."),
						FText::FromString(DependencyAsset->GetName()),
						FText::FromString(FoundObject->GetClass()->GetName())));

				return false;
			}

			UBlueprint* FoundBlueprint = Cast<UBlueprint>(FoundObject);
			if (FoundBlueprint)
			{
				// Skip any blueprints that fail to load
				if (FoundBlueprint->GeneratedClass == nullptr)
				{
					continue;
				}
			}

			const FName VersionTag("MHAssetVersion");
			UE::MetaHuman::FMetaHumanAssetVersion CurrentMetaHumanVersion = GetCurrentMetaHumanAssetVersion();
			if (const TMap<FName, FString>* Metadata = FMetaData::GetMapForObject(FoundObject))
			{
				if (const FString* AssetMetaHumanVersionStr = Metadata->Find(VersionTag))
				{
					UE::MetaHuman::FMetaHumanAssetVersion AssetMetaHumanVersion(*AssetMetaHumanVersionStr);
					if (AssetMetaHumanVersion >= CurrentMetaHumanVersion)
					{
						// This should never occur, dependencies that are up to date and about to be used should not be marked for delete
						if (!FoundObject->IsValidLowLevel()
							|| FoundObject->HasAnyFlags(RF_BeginDestroyed | RF_FinishDestroyed)
							|| FoundObject->HasAnyInternalFlags(EInternalObjectFlags::Garbage))
						{
							UE_LOGFMT(LogMetaHumanCharacterEditor, Verbose,
								"DuplicateDepedenciesToNewRoot: cannot reuse Common asset {0} — existing up-to-date target is pending destruction; aborting Assemble.",
								*DependencyAsset->GetName());
							return false;
						}

						OutDuplicatedDependencies.Emplace(DependencyAsset, FoundObject);
						continue;
					}
				}
			}

			if (FoundBlueprint)
			{
				// Rename any existing object out of the way
				if (!FoundBlueprint->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_SkipGeneratedClasses))
				{
					continue;
				}

				// Rename the generated classes away to ensure duplicate object can replace the principal
				// asset without issues. This can be a problem if duplicating on top of an old control rig
				// asset, as the generated class will be of type URigVMBlueprintGeneratedClass and the new
				// one will be UControlRigBlueprintGeneratedClass, which will cause a crash during the call to
				// duplicate object.
				const FName UniqueName = MakeUniqueObjectName(GetTransientPackage(), FoundBlueprint->StaticClass());
				FoundBlueprint->RenameGeneratedClasses(*UniqueName.ToString(), GetTransientPackage(), REN_DontCreateRedirectors);
			}

			// Any loaded MIDs/MICs of this (older version) MI need to be deleted since their render proxies
			// could cause a crash during the render resource update, after the MI is replaced with the latest one.
			// Defer to after the duplication loop so we can pass the full set of just-produced/just-reused dependency targets as a protected set 
			if (UMaterialInterface* ParentMI = Cast<UMaterialInterface>(FoundObject))
			{
				MaterialParentsForChildCleanup.AddUnique(ParentMI);
			}
		}

		// Duplicate the dependency to the target package so it becomes its new principal asset
		const FString AssetName = DependencyAsset->GetName();
		UObject* DuplicatedDependency = DuplicateObject(DependencyAsset, TargetPackage, *AssetName);
		NewAssets.Add(TStrongObjectPtr<UObject>(DuplicatedDependency));

		// Set the MH version for the new asset
		FMetaHumanCharacterEditorBuild::SetMetaHumanVersionMetadata(DuplicatedDependency);

		DuplicatedDependency->MarkPackageDirty();
		AssetRegistry.AssetCreated(DuplicatedDependency);

		OutDuplicatedDependencies.Emplace(DependencyAsset, DuplicatedDependency);
	}

	// Remove MIs & MICs that have an out of date parent MI, but ensure this does not touch any of the dependency MIs
	{
		TSet<UObject*> NewDependencies;
		NewDependencies.Reserve(OutDuplicatedDependencies.Num());
		Algo::Transform(OutDuplicatedDependencies, NewDependencies, &TPair<UObject*, UObject*>::Value);

		for (UMaterialInterface* ParentMI : MaterialParentsForChildCleanup)
		{
			if (ParentMI && ParentMI->IsValidLowLevel())
			{
				DeleteMaterialInstanceChildren(ParentMI, &NewDependencies);
			}
		}

		// MH-18820: RecacheUniformExpressions calls in DeleteMaterialInstanceChildren() only enqueue the proxy 
		// onto FMaterialRenderProxy::DeferredUniformExpressionCacheRequests. Run an explicit flush here to
		// ensure that all null'ed resources are updated
		ENQUEUE_RENDER_COMMAND(FMetaHumanCharacterEditorBuild_UpdateDeferredCachedUniformExpressions)(
			[](FRHICommandListImmediate& RHICmdList)
			{
				FMaterialRenderProxy::UpdateDeferredCachedUniformExpressions(RHICmdList);
			});
		FlushRenderingCommands();
	}

	TArray<UObject*> DuplicatedDependenciesArray;
	OutDuplicatedDependencies.GenerateValueArray(DuplicatedDependenciesArray);
	InOutObjectsToReplaceWithin.Append(DuplicatedDependenciesArray);

	TArray<ObjectTools::FReplaceRequest> ReplaceRequests;

	TArray<TArray<UObject*>> Storage;

	// Ensure compilation has finished for duplicated objects since replacing refs
	// can potentially trigger further compilation requests. Done BEFORE building
	// ReplaceRequests so each Request.New is read from post-flush state and never
	// captures a UBlueprint::GeneratedClass that the reinstancer subsequently
	// renames to REINST_* and the internal CollectGarbage reclaims.
	FAssetCompilingManager::Get().FinishCompilationForObjects(DuplicatedDependenciesArray);

	// Hold strong refs to every Request.New across ForceReplaceReferences.
	TArray<TStrongObjectPtr<UObject>> RequestNewRoots;
	RequestNewRoots.Reserve(OutDuplicatedDependencies.Num() * 2);

	// Perform the actual reference placement.
	for (const TPair<UObject*, UObject*>& DependencyPair : OutDuplicatedDependencies)
	{
		UObject* OldObject = DependencyPair.Key;
		UObject* ObjectToReplaceWith = DependencyPair.Value;

		DuplicatingDependenciesSlowTask.EnterProgressFrame(1.0f, FText::Format(LOCTEXT("UpdatingReferences", "Updating references for '{0}'"), FText::FromName(OldObject->GetFName())));

		TArray<UObject*>& OldObjectArray = Storage.AddDefaulted_GetRef();
		OldObjectArray.Add(OldObject);

		if (ObjectToReplaceWith != nullptr)
		{
			RequestNewRoots.Emplace(ObjectToReplaceWith);
		}

		ReplaceRequests.Emplace(ObjectTools::FReplaceRequest
			{
				.New = ObjectToReplaceWith,
				.Old = MakeArrayView(OldObjectArray)
			});

		if (UBlueprint* OldBlueprint = Cast<UBlueprint>(OldObject))
		{
			UBlueprint* NewBlueprint = Cast<UBlueprint>(ObjectToReplaceWith);
			UClass* OldClass = OldBlueprint->GeneratedClass;

			if (OldClass != nullptr && NewBlueprint != nullptr && NewBlueprint->GeneratedClass != nullptr)
			{
				UClass* ClassToReplaceWith = NewBlueprint->GeneratedClass;
			
				TArray<UObject*>& OldClassArray = Storage.AddDefaulted_GetRef();
				OldClassArray.Add(OldClass);

				RequestNewRoots.Emplace(ClassToReplaceWith);

				// Replace any references to the blueprint generated classes
				ReplaceRequests.Emplace(ObjectTools::FReplaceRequest
					{
						.New = ClassToReplaceWith,
						.Old = MakeArrayView(OldClassArray)
					});
			}
		}
	}

	// MH-18820: Force GC to actually destroy the MarkAsGarbage'd MICs left over
	// from the earlier DeleteMaterialInstanceChildren cleanup.
	// Note that this explicit GC call is not blocked by the FGCScopeGuard in FMetaHumanCharacterEditorBuild::BuildMetaHumanCharacter()
	TryCollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);

	ObjectTools::ForceReplaceReferences(ReplaceRequests, InOutObjectsToReplaceWithin);

	// Compile duplicated BPs. This enables LS animation on MetaHuman BP and only needs to happen when new asset is created
	for (const TStrongObjectPtr<UObject>& StrongNewAsset : NewAssets)
	{
		if (UBlueprint* DuplicatedBP = Cast<UBlueprint>(StrongNewAsset.Get()))
		{
			const FBPCompileRequest Request(DuplicatedBP, EBlueprintCompileOptions::SkipGarbageCollection, nullptr);
			FBlueprintCompilationManager::CompileSynchronously(Request);
			DuplicatedBP->PreEditChange(nullptr);
			DuplicatedBP->PostEditChange();
		}
	}

	return true;
}

void FMetaHumanCharacterEditorBuild::DeleteMaterialInstanceChildren(TNotNull<UMaterialInterface*> InParentMI, const TSet<UObject*>* InProtectedAssets)
{
	TArray<UMaterialInstance*> ChildMIs;
	// Limit the search to MID and MIC types
	ForEachObjectOfClasses(
		{ UMaterialInstanceDynamic::StaticClass(), UMaterialInstanceConstant::StaticClass() },
		[InParentMI, InProtectedAssets, &ChildMIs](UObject* Obj)
		{
			if (UMaterialInstance* MI = Cast<UMaterialInstance>(Obj))
			{
				// Skip garbage objects
				if (MI->HasAnyInternalFlags(EInternalObjectFlags::Garbage) || !MI->IsChildOf(InParentMI))
				{
					return;
				}
				if (InProtectedAssets && InProtectedAssets->Contains(MI))
				{
					return;
				}
				ChildMIs.Add(MI);
			}
		});

	for (UMaterialInstance* MI : ChildMIs)
	{
		// MH-18820: Two-track treatment depending on whether this is a persistent asset or a transient runtime MI.
		if (MI->HasAnyFlags(RF_Standalone))
		{
			// Invalidate any render proxy state of this MI
			MI->RecacheUniformExpressions(/*bRecreateUniformBuffer=*/true);
		}
		else
		{
			// Destroy transient MIs. Null its texture parameter values first so
			// the proxy's last in-flight evaluation (before destruction completes) reads nullptr instead
			// of a UTexture that may itself be about to be garbage-collected
			for (FTextureParameterValue& TPV : MI->TextureParameterValues)
			{
				TPV.ParameterValue = nullptr;
			}
			MI->MarkAsGarbage();
		}
	}
}

TSoftClassPtr<UMetaHumanCollectionPipeline> FMetaHumanCharacterEditorBuild::GetDefaultPipelineClass(EMetaHumanDefaultPipelineType InPipelineType, EMetaHumanQualityLevel InQualityLevel)
{
	TSoftClassPtr<UMetaHumanCollectionPipeline> OutPipelineClass;
	
	if (const UMetaHumanCharacterPaletteProjectSettings* Settings = GetDefault<UMetaHumanCharacterPaletteProjectSettings>())
	{
		switch (InPipelineType)
		{
			case EMetaHumanDefaultPipelineType::Cinematic:
			{
				// When the pipeline type is cinematic, quality level is always cinematic
				if (const TSoftClassPtr<UMetaHumanCollectionPipeline>* FoundPipeline = Settings->DefaultCharacterLegacyPipelines.Find(EMetaHumanQualityLevel::Cinematic))
				{
					OutPipelineClass = *FoundPipeline;
				}
				break;
			}
			case EMetaHumanDefaultPipelineType::Optimized:
			{
				// Make sure quality level is valid for the selected pipeline type
				if (InQualityLevel == EMetaHumanQualityLevel::Cinematic)
				{
					InQualityLevel = EMetaHumanQualityLevel::High;
				}

				if (const TSoftClassPtr<UMetaHumanCollectionPipeline>* FoundPipeline = Settings->DefaultCharacterLegacyPipelines.Find(InQualityLevel))
				{
					OutPipelineClass = *FoundPipeline;
				}
				break;
			}
			case EMetaHumanDefaultPipelineType::UEFN:
			{
				if (const TSoftClassPtr<UMetaHumanCollectionPipeline>* FoundPipeline = Settings->DefaultCharacterUEFNPipelines.Find(InQualityLevel))
				{
					OutPipelineClass = *FoundPipeline;
				}
				break;
			}
			
			default:
				break;
		}
	}

	if (IModularFeatures::Get().IsModularFeatureAvailable(IMetaHumanCharacterBuildExtender::FeatureName))
	{
		TArray<IMetaHumanCharacterBuildExtender*> Extenders = IModularFeatures::Get().GetModularFeatureImplementations<IMetaHumanCharacterBuildExtender>(IMetaHumanCharacterBuildExtender::FeatureName);
		for (IMetaHumanCharacterBuildExtender* Extender : Extenders)
		{
			const TSoftClassPtr<UMetaHumanCollectionPipeline> OverwritePipeline = Extender->GetOverwritePipeline(InPipelineType, InQualityLevel);
			if (!OverwritePipeline.IsNull())
			{
				OutPipelineClass = OverwritePipeline;
			}
		}
	}

	return OutPipelineClass;
}

void FMetaHumanCharacterEditorBuild::ReportMessageLogErrors(bool bWasSuccessful, const FText& InSuccessMessageText, const FText& FailureMessageText)
{
	FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>("MessageLog");
	TSharedRef<IMessageLogListing> MetaHumanMessageLog = MessageLogModule.GetLogListing(UE::MetaHuman::MessageLogName);

	// If any errors were logged to the Message Log, consider the build a failure and pop 
	// up a notification with a button to show the Message Log.
	if (MetaHumanMessageLog->NumMessages(EMessageSeverity::Error) > 0)
	{
		MetaHumanMessageLog->NotifyIfAnyMessages(FailureMessageText, EMessageSeverity::Error, true);
		FMessageLog(UE::MetaHuman::MessageLogName).Error(FailureMessageText);
	}
	else if (!bWasSuccessful)
	{
		// The build failed but no errors were logged, so don't prompt the user to view
		// the Message Log.
		UE::MetaHuman::Build::ShowNotification(FailureMessageText, SNotificationItem::ECompletionState::CS_Fail);
		FMessageLog(UE::MetaHuman::MessageLogName).Error(FailureMessageText);
	}
	else if (!InSuccessMessageText.IsEmpty())
	{
		UE::MetaHuman::Build::ShowNotification(InSuccessMessageText, SNotificationItem::ECompletionState::CS_Success);
		FMessageLog(UE::MetaHuman::MessageLogName).Info(InSuccessMessageText);
	}

	if (!bWasSuccessful)
	{
		MetaHumanMessageLog->Open();
	}
}

void FMetaHumanCharacterEditorBuild::BuildMetaHumanCharacter(TNotNull<UMetaHumanCharacter*> InMetaHumanCharacter, const FMetaHumanCharacterEditorBuildParameters& InParams)
{
	using namespace UE::MetaHuman::Build;

	// Clear the message log to avoid confusion with previous builds, and allow the below code to
	// detect if any errors were logged during this build.
	FMessageLogModule& MessageLogModule = FModuleManager::LoadModuleChecked<FMessageLogModule>("MessageLog");
	MessageLogModule.GetLogListing(UE::MetaHuman::MessageLogName)->ClearMessages();

	// If we are using a Common path, then check if we are about to overwrite other MH assets
	if (!InParams.CommonFolderPath.IsEmpty())
	{
		if (!ShouldWriteInTargetFolders(InParams.AbsoluteBuildPath, InParams.CommonFolderPath))
		{
			const FText SuccessMessageText = FText::GetEmpty();
			const FText FailureMessageText = LOCTEXT("CanWriteInCommonFolderFailed", "Cannot write to the Common folder");
			ReportMessageLogErrors(false, SuccessMessageText, FailureMessageText);
			return;
		}
	}

	const FString CharacterName = InParams.NameOverride.IsEmpty() ? InMetaHumanCharacter->GetName() : InParams.NameOverride;
	const FString CharacterPath = InMetaHumanCharacter->GetPathName();

	const FString TargetBuildPath = InParams.AbsoluteBuildPath.IsEmpty()
		? InMetaHumanCharacter->GetInternalCollection()->GetUnpackFolder()
		: InParams.AbsoluteBuildPath;

	// Check that the target path is a valid place to put a MetaHuman by checking that it begins 
	// with a valid mount point, such as /Game, /SomePlugin, etc.
	{
		const bool bWithoutSlashes = false;
		const FName TargetMountPoint = FPackageName::GetPackageMountPoint(TargetBuildPath, bWithoutSlashes);
		if (!FPackageName::MountPointExists(TargetMountPoint.ToString()))
		{
			ShowNotification(LOCTEXT("ErrorInvalidRootDirectory", "The Root Directory in the Assembly settings must be set to a valid directory, e.g. /Game/MetaHumans"), SNotificationItem::ECompletionState::CS_Fail);
			return;
		}
	}

	// Path to location the MetaHuman assets will be stored
	const FString AbsBuildPath = TargetBuildPath / CharacterName;

	// Check that the build path is valid
	{
		const bool bIncludeReadOnlyRoots = false;
		FText OutReason;
		if (!FPackageName::IsValidLongPackageName(AbsBuildPath, bIncludeReadOnlyRoots, &OutReason))
		{
			const FText SuccessMessageText = FText::GetEmpty();
			const FText FailureMessageText = FText::Format(LOCTEXT("InvalidFullBuildPath", "Invalid assembly path, reason: {0}"), OutReason);
			ReportMessageLogErrors(false, SuccessMessageText, FailureMessageText);
			return;
		}
	}

	const FString CollectionName = FString::Format(TEXT("{0}_Collection"), { CharacterName });
	// Collection won't be kept after assembly is done
	const bool bMakePackageTransient = true;

	UMetaHumanCollection* Collection = Cast<UMetaHumanCollection>(CreateNewGeneratedAsset(
		AbsBuildPath,
		CollectionName,
		UMetaHumanCollection::StaticClass(),
		InMetaHumanCharacter->GetInternalCollection(),
		bMakePackageTransient));

	if (!Collection)
	{
		ShowNotification(LOCTEXT("ErrorCreatingCollection", "Failed to create MetaHuman Character Collection asset"), SNotificationItem::ECompletionState::CS_Fail);
		return;
	}

	if (InParams.PipelineOverride)
	{
		Collection->SetPipeline(InParams.PipelineOverride);
	}

	if (!Collection->GetPipeline())
	{
		ShowNotification(LOCTEXT("ErrorCollectionWithoutPipeline", "The generated MetaHuman Collection has no Pipeline assigned. Check the DefaultCharacterPipelineClass project setting."), SNotificationItem::ECompletionState::CS_Fail);
		return;
	}

	if (!Collection->GetEditorPipeline())
	{
		ShowNotification(LOCTEXT("ErrorCollectionWithoutEditorPipeline", "The Pipeline assigned to the generated MetaHuman Collection has no Editor Pipeline. Check the properties of the assigned Pipeline."), SNotificationItem::ECompletionState::CS_Fail);
		return;
	}

	if (!Collection->ContainsItem(InMetaHumanCharacter->GetInternalCollectionKey()))
	{
		ShowNotification(LOCTEXT("ErrorCharacterNotInCollection", "The generated MetaHuman Collection has no Character with the expected item key"), SNotificationItem::ECompletionState::CS_Fail);
		return;
	}
	
	TUniquePtr<UMetaHumanCharacterValidationContext::FScopedReport> ScopedValidationReport;

	if (InParams.bEnableWardrobeItemValidation)
	{
		UMetaHumanCharacterValidationContext::FBeginReportParams ReportParams;
		ReportParams.ObjectToValidate = InMetaHumanCharacter;

		ScopedValidationReport = MakeUnique<UMetaHumanCharacterValidationContext::FScopedReport>(ReportParams);

		// Set the validation context in the pipeline
		Collection->GetMutablePipeline()->GetMutableEditorPipeline()->SetValidationContext(ScopedValidationReport->Context.Get());
	}	

	// Force use of absolute path when building from MHC
	Collection->UnpackPathMode = EMetaHumanCharacterUnpackPathMode::Absolute;
	Collection->UnpackFolderPath = AbsBuildPath;

	if (Collection->GetEditorPipeline()->GetEditorActorClass())
	{
		const FString InstanceName = FString::Format(TEXT("{0}_Instance"), { CharacterName });

		// This Instance will reference the unpacked assets, so that the actor blueprint can find them
		UMetaHumanInstance* Instance = Cast<UMetaHumanInstance>(CreateNewGeneratedAsset(
			AbsBuildPath,
			InstanceName,
			UMetaHumanInstance::StaticClass(),
			Collection->GetDefaultInstance(),
			bMakePackageTransient));

		if (!Instance)
		{
			ShowNotification(LOCTEXT("ErrorCreatingInstance", "Failed to create MetaHuman Instance asset"), SNotificationItem::ECompletionState::CS_Fail);
			return;
		}

		Instance->SetMetaHumanCollection(Collection);

		// Select the character being built as the option for the Character slot
		Instance->SetSingleSlotSelection(UE::MetaHuman::CharacterPipelineSlots::Character, InMetaHumanCharacter->GetInternalCollectionKey());

		// Call BeginCharacterEditorAssemble for the pipeline to prepare the unpack operation	
		const FString CharacterNameToUse = InParams.NameOverride.IsEmpty() ? CharacterName : InParams.NameOverride;
		if (!Collection->GetMutablePipeline()->GetMutableEditorPipeline()->BeginCharacterEditorAssemble(Collection, CharacterNameToUse))
		{
			const FText SuccessMessageText = FText::GetEmpty();
			const FText FailureMessageText = LOCTEXT("BeginCharacterEditorAssembleFailed", "Failed to initialize MetaHuman Character assembly");
			ReportMessageLogErrors(false, SuccessMessageText, FailureMessageText);
			return;
		}

		// If there is a level sequence opened close it now and reopened it once assembly is complete
		// as there is potential for the assembly process to try and override assets being used by it
		// causing the engine to crash
		ULevelSequence* LevelSequence = ULevelSequenceEditorBlueprintLibrary::GetCurrentLevelSequence();
		FMovieSceneSequencePlaybackParams GlobalPosition;

		if (LevelSequence)
		{
			GlobalPosition = ULevelSequenceEditorBlueprintLibrary::GetGlobalPosition();
			ULevelSequenceEditorBlueprintLibrary::CloseLevelSequence();
		}

		ON_SCOPE_EXIT
		{
			if (LevelSequence)
			{
				ULevelSequenceEditorBlueprintLibrary::OpenLevelSequence(LevelSequence);
				ULevelSequenceEditorBlueprintLibrary::SetGlobalPosition(GlobalPosition);
			}

			Collection->GetMutablePipeline()->GetMutableEditorPipeline()->EndCharacterEditorAssemble(Collection);
		};
		
		// For legacy export, newly created objects (Instance, Collection and Blueprint) and it's packages are marked as
		// transient as we don't want to export them but they'll be targets for the GC. Since BP compilation triggers
		// GC, we need to keep Instance and Collection in memory throughout this process. Currently the build process is
		// synchronous, so we can just reclaim the memory once we leave the scope.
		// In non-legacy export we don't care about GC as we're creating non-transient packages.
		TGCObjectsScopeGuard<UObject> GCGuard_InstanceAndPallete({ Instance, Collection });

		const FString BlueprintShortName = FString::Format(TEXT("BP_{0}"), { CharacterName });

		UMetaHumanCollectionEditorPipeline::FWriteBlueprintSettings WriteBlueprintSettings;
		WriteBlueprintSettings.BlueprintPath = Collection->GetUnpackFolder() / BlueprintShortName;
		WriteBlueprintSettings.QualityLevel = InParams.PipelineQuality;
		WriteBlueprintSettings.AnimationSystemName = InParams.AnimationSystemName;

		UBlueprint* GeneratedBlueprint = Collection->GetEditorPipeline()->WriteActorBlueprint(WriteBlueprintSettings);

		if (!GeneratedBlueprint)
		{
			const FText SuccessMessageText = FText::GetEmpty();
			const FText FailureMessageText = LOCTEXT("BlueprintGenerationFailed", "MetaHuman Blueprint generation failed");
			ReportMessageLogErrors(false, SuccessMessageText, FailureMessageText);

			return;
		}

		// Make sure that BP doesn't get GC'ed
		TGCObjectScopeGuard<UBlueprint> GCGuard_Blueprint(GeneratedBlueprint);
		
		// Build collection
		{
			TOptional<EMetaHumanBuildStatus> BuildStatus;

			Collection->Build(
				FInstancedStruct(),
				UMetaHumanCollection::FOnBuildComplete::CreateLambda([&BuildStatus](EMetaHumanBuildStatus Result) { BuildStatus = Result; }),
				Instance->ToPinnedSlotSelections(EMetaHumanUnusedSlotBehavior::PinnedToEmpty));

			// For now, we assume Build completes synchronously
			check(BuildStatus.IsSet());

			if (BuildStatus.GetValue() == EMetaHumanBuildStatus::Failed)
			{
				UE_LOGFMT(LogMetaHumanCharacterEditor, Error, "Collection build failed");

				const FText FailureMessageText = LOCTEXT("CharacterAssemblyFailed", "MetaHuman Character assembly failed");
				ReportMessageLogErrors(false, FText::GetEmpty(), FailureMessageText);

				return;
			}
		}

		// Unpack collection assets
		{
			TOptional<EMetaHumanCharacterAssetsUnpackResult> UnpackResult;

			Collection->UnpackAssets(FOnMetaHumanCharacterAssetsUnpacked::CreateLambda(
				[&UnpackResult](EMetaHumanCharacterAssetsUnpackResult Result) { UnpackResult = Result; }));

			// For now, we assume unpack completes synchronously
			check(UnpackResult.IsSet());

			if (UnpackResult.GetValue() == EMetaHumanCharacterAssetsUnpackResult::Failed)
			{
				UE_LOGFMT(LogMetaHumanCharacterEditor, Error, "Collection unpack failed");

				const FText FailureMessageText = LOCTEXT("CharacterAssemblyFailed", "MetaHuman Character assembly failed");
				ReportMessageLogErrors(false, FText::GetEmpty(), FailureMessageText);

				return;
			}
		}

		// Assemble instance
		{
			TOptional<EMetaHumanCharacterAssemblyResult> AssemblyResult;

			Instance->Assemble(FMetaHumanCharacterAssembledNative::CreateLambda(
				[&AssemblyResult](EMetaHumanCharacterAssemblyResult Result) { AssemblyResult = Result; }));

			// For now, we assume assembly completes synchronously
			check(AssemblyResult.IsSet());

			if (AssemblyResult.GetValue() == EMetaHumanCharacterAssemblyResult::Failed)
			{
				UE_LOGFMT(LogMetaHumanCharacterEditor, Error, "Instance assembly failed");

				const FText FailureMessageText = LOCTEXT("CharacterAssemblyFailed", "MetaHuman Character assembly failed");
				ReportMessageLogErrors(false, FText::GetEmpty(), FailureMessageText);

				return;
			}
		}

		// Unpack instance
		if (!Instance->TryUnpack(Collection->GetUnpackFolder()))
		{
			UE_LOGFMT(LogMetaHumanCharacterEditor, Error, "Instance unpack failed");

			const FText FailureMessageText = LOCTEXT("CharacterAssemblyFailed", "MetaHuman Character assembly failed");
			ReportMessageLogErrors(false, FText::GetEmpty(), FailureMessageText);

			return;
		}

		// Copy dependencies and fix up the actor blueprint
		{
			// Protect the objects in these TSets from being deleted in case a GC is triggered while copying
			FGCScopeGuard GCGuard;

			// Copy dependencies from the plugin assets
			// Note that we do this *before* updating the BP components since resolving references trigger multiple post edit events
			// This is particularly problematic for Groom Components who rebuild on every event and may result in crashes from race conditions
			if (!InParams.CommonFolderPath.IsEmpty())
			{
				// Gather the root objects of the assembled output
				TArray<UObject*> RootObjects;
				const FInstancedStruct& AssemblyOutput = Instance->GetAssemblyOutput();
				CollectUObjectReferencesFromStruct(AssemblyOutput.GetScriptStruct(), AssemblyOutput.GetMemory(), RootObjects);
				RootObjects.Add(GeneratedBlueprint);

				// Gather additional root objects required by the registered extenders. 
				if (IModularFeatures::Get().IsModularFeatureAvailable(IMetaHumanCharacterBuildExtender::FeatureName))
				{
					TArray<IMetaHumanCharacterBuildExtender*> Extenders = IModularFeatures::Get().GetModularFeatureImplementations<IMetaHumanCharacterBuildExtender>(IMetaHumanCharacterBuildExtender::FeatureName);
					for (IMetaHumanCharacterBuildExtender* Extender : Extenders)
					{
						Extender->SetCommonPath(InParams.CommonFolderPath);
						RootObjects.Append(Extender->GetRootObjects(InParams));
					}
				}

				TSet<UObject*> AllAssetDependencies;
				CollectDependencies(RootObjects, {}, AllAssetDependencies);

				TSet<UObject*> PluginDependencies;
				TSet<UObject*> UnpackedDependencies;

				// Collect package root paths to copy assets from.
				TSet<FName> PackageRootsToCopyFrom = { UE_PLUGIN_NAME };
				if (IModularFeatures::Get().IsModularFeatureAvailable(IMetaHumanCharacterBuildExtender::FeatureName))
				{
					TArray<IMetaHumanCharacterBuildExtender*> Extenders = IModularFeatures::Get().GetModularFeatureImplementations<IMetaHumanCharacterBuildExtender>(IMetaHumanCharacterBuildExtender::FeatureName);
					for (IMetaHumanCharacterBuildExtender* Extender : Extenders)
					{
						PackageRootsToCopyFrom.Append(Extender->GetPackageRootsToCopyFrom());
					}
				}

				// Select the packages of the objects that are in the plugin content
				Algo::CopyIf(AllAssetDependencies, PluginDependencies,
					[&PackageRootsToCopyFrom](const UObject* Obj) -> bool
					{
						const FName PackageRoot = FPackageName::GetPackageMountPoint(Obj->GetPackage()->GetName());
						return PackageRootsToCopyFrom.Contains(PackageRoot);
					});

				// Select the packages of the objects that are in the plugin content
				// The following is based on the assumption that unpacked assets were create in the project and do not reference any non-assembled assets
				const FString UnpackFolder = Collection->GetUnpackFolder();
				Algo::CopyIf(AllAssetDependencies, UnpackedDependencies,
					[UnpackFolder](const UObject* Obj) -> bool
					{
						const FString PackageName = Obj->GetPackage()->GetName();
						return PackageName.StartsWith(UnpackFolder);
					});

				// Add the root objects to get the full array of everything unpacked by the assembly
				UnpackedDependencies.Append(RootObjects);

				TMap<UObject*, UObject*> DuplicatedDependencies;
				if (!DuplicateDepedenciesToNewRoot(PluginDependencies, InParams.CommonFolderPath, UnpackedDependencies, DuplicatedDependencies,
					[](const UObject* Obj) -> bool
					{
						return true;
					}))
				{
					const FText FailureMessageText = LOCTEXT("CommonAssetConflict",
						"MetaHuman assembly failed due to conflicting assets in the Common folder. Check the Message Log for details.");
					ReportMessageLogErrors(false, FText::GetEmpty(), FailureMessageText);
					return;
				}

				if (IModularFeatures::Get().IsModularFeatureAvailable(IMetaHumanCharacterBuildExtender::FeatureName))
				{
					TArray<IMetaHumanCharacterBuildExtender*> Extenders = IModularFeatures::Get().GetModularFeatureImplementations<IMetaHumanCharacterBuildExtender>(IMetaHumanCharacterBuildExtender::FeatureName);
					for (IMetaHumanCharacterBuildExtender* Extender : Extenders)
					{
						Extender->PostDuplicateDependencies(AbsBuildPath, Instance);
					}
				}
			}

			Collection->GetEditorPipeline()->UpdateActorBlueprint(Instance, GeneratedBlueprint);

			// Figure out the quality level being exported to add the MHExportQuality metadata tag in the blueprint
			// TODO: This information should come from the assembly tool but the FMetaHumanCharacterEditorBuildParameters is public and its layout can't be changed
			EMetaHumanQualityLevel QualityLevel = EMetaHumanQualityLevel::Cinematic;
			const UMetaHumanCharacterPaletteProjectSettings* BuildSettings = GetDefault<UMetaHumanCharacterPaletteProjectSettings>();
			for (const TPair<EMetaHumanQualityLevel, TSoftClassPtr<UMetaHumanCollectionPipeline>>& LegacyPipelinePair : BuildSettings->DefaultCharacterLegacyPipelines)
			{
				const TSoftClassPtr<UMetaHumanCollectionPipeline> LegacyPipeline = LegacyPipelinePair.Value;
				if (Collection->GetPipeline()->GetClass() == LegacyPipeline.Get())
				{
					QualityLevel = LegacyPipelinePair.Key;
					break;
				}
			}

			const FString QualityLevelStr = StaticEnum<EMetaHumanQualityLevel>()->GetAuthoredNameStringByValue((int64) QualityLevel);
			TNotNull<UPackage*> BlueprintPackage = GeneratedBlueprint->GetPackage();
			FMetaData& BlueprintMetadata = BlueprintPackage->GetMetaData();
			BlueprintMetadata.SetValue(GeneratedBlueprint, TEXT("MHExportQuality"), *QualityLevelStr);

			// Recompile the BP since some of its references were updated to point to the common assets
			const FBPCompileRequest Request(GeneratedBlueprint, EBlueprintCompileOptions::SkipGarbageCollection, nullptr);
			FBlueprintCompilationManager::CompileSynchronously(Request);
			GeneratedBlueprint->PreEditChange(nullptr);
			GeneratedBlueprint->PostEditChange();

			UE::MetaHuman::Analytics::RecordBuildPipelineCharacterEvent(InMetaHumanCharacter, Collection->GetPipeline()->GetClass());
		}

		const FText SuccessMessageText = LOCTEXT("CharacterAssemblySucceeded", "MetaHuman Character assembly succeeded");
		ReportMessageLogErrors(true, SuccessMessageText, FText::GetEmpty());
	}
	else
	{
		const FText SuccessMessageText = FText::GetEmpty();
		const FText FailureMessageText = LOCTEXT("NoActorClassSupported", "No Actor class supported by the MetaHuman pipeline");
		ReportMessageLogErrors(false, SuccessMessageText, FailureMessageText);
	}
}

void FMetaHumanCharacterEditorBuild::StripLODsFromMesh(TNotNull<USkeletalMesh*> InSkeletalMesh, const TArray<int32>& InLODsToKeep)
{
	if (InLODsToKeep.IsEmpty())
	{
		return;
	}

	int32 MaxLOD = InSkeletalMesh->GetLODNum();

	// Check to see if there are any invalid LOD index to remove
	const bool bHasInvalidLOD = Algo::AnyOf(InLODsToKeep, [MaxLOD](int32 LODIndexToCheck)
	{
		return LODIndexToCheck >= MaxLOD;
	});

	if (bHasInvalidLOD)
	{
		return;
	}

	TArray<int32> LODsToRemove;
	USkeletalMeshLODSettings* LODSettings = InSkeletalMesh->GetLODSettings();

	// Find which LODs to remove
	for (int32 LODIndex = 0; LODIndex < MaxLOD; ++LODIndex)
	{
		const FSkeletalMeshLODInfo* LODInfo = InSkeletalMesh->GetLODInfo(LODIndex);
		if (!InLODsToKeep.Contains(LODIndex))
		{
			LODsToRemove.Add(LODIndex);
		}
	}

	if (LODsToRemove.IsEmpty())
	{
		return;
	}

	LODsToRemove.Sort();

	InSkeletalMesh->Modify();
	{
		// Scope the LOD removal so we can remove the materials after.
		// This forces a build of the skeletal mesh at the end of the scope
		// which allows materials to be changed without issues
		FScopedSkeletalMeshPostEditChange ScopedPostEditChange{ InSkeletalMesh };
		FSkeletalMeshUpdateContext UpdateContext;
		UpdateContext.SkeletalMesh = InSkeletalMesh;

		if (TSharedPtr<IDNAReader> DNAReader = USkelMeshDNAUtils::GetDNAReader(InSkeletalMesh))
		{
			// Remove LDOs from the attached DNA using DNACalib SetLODs command

			TArray<uint16> LODsToSet;
			Algo::Transform(InLODsToKeep, LODsToSet, [](int32 LODIndex)
							{
								return static_cast<uint16>(LODIndex);
							});
			FDNACalibSetLODsCommand SetLODsCommand{ LODsToSet };

			TSharedPtr<FDNACalibDNAReader> OutputDNAReader = MakeShared<FDNACalibDNAReader>(DNAReader.Get());
			SetLODsCommand.Run(OutputDNAReader.Get());
			USkelMeshDNAUtils::SetDNAReader(InSkeletalMesh, OutputDNAReader, EDNACopyPolicy::Alias, ERigLogicInitPolicy::Defer);
			UDNA* DNAAsset = USkelMeshDNAUtils::GetMeshDNAAsset(InSkeletalMesh);
			if (DNAAsset)
			{
				DNAAsset->RestoreLegacyUEMHCCompatibility();
			}
			else
			{
				UDNAAsset* LegacyDNAAsset = USkelMeshDNAUtils::GetMeshDNA(InSkeletalMesh);
				if (LegacyDNAAsset)
				{
					LegacyDNAAsset->RestoreLegacyUEMHCCompatibility();
				}
			}
		}

		// Finally remove the LODs from the skeletal mesh
		for (int32 LODIndex = LODsToRemove.Num() - 1; LODIndex >= 0; LODIndex--)
		{
			const int32 LODToRemove = LODsToRemove[LODIndex];
			FLODUtilities::RemoveLOD(UpdateContext, LODToRemove);
		}
	}

	// now LODs are removed, we have to see if those materials are all used
	// max LOD has been modified, so update it
	MaxLOD = InSkeletalMesh->GetLODNum();

	const int32 MaterialCount = InSkeletalMesh->GetMaterials().Num();
	TBitArray<> UsedFlags(false, MaterialCount);

	for (int32 LODIndex = 0; LODIndex < MaxLOD; ++LODIndex)
	{
		const FSkeletalMeshLODInfo* LODInfo = InSkeletalMesh->GetLODInfo(LODIndex);

		if (LODInfo->LODMaterialMap.IsEmpty())
		{
			// If the LODMaterialMap is empty it means this LOD uses all materials from the skeletal mesh
			// Set all materials as being used and break
			UsedFlags.Init(true, MaterialCount);
			break;
		}
		else
		{
			for (int32 MaterialIndex : LODInfo->LODMaterialMap)
			{
				if (UsedFlags.IsValidIndex(MaterialIndex))
				{
					UsedFlags[MaterialIndex] = true;
				}
			}
		}
	}

	if (UsedFlags.CountSetBits() < MaterialCount)
	{
		// iterate from back and remove materials that are not used
		for (TBitArray<>::FConstReverseIterator BitIter(UsedFlags); BitIter; ++BitIter)
		{
			// if it's not used
			if (!BitIter.GetValue())
			{
				const int32 MaterialIndexToRemove = BitIter.GetIndex();

				// remove from end
				InSkeletalMesh->GetMaterials().RemoveAt(MaterialIndexToRemove);

				const int32 NumLODInfos = InSkeletalMesh->GetLODNum();

				// When we delete a material slot we need to fix all MaterialIndex after the deleted index
				for (int32 LODInfoIdx = 0; LODInfoIdx < NumLODInfos; LODInfoIdx++)
				{
					const FSkeletalMeshLODModel& LODModel = InSkeletalMesh->GetImportedModel()->LODModels[LODInfoIdx];

					TArray<int32>& LODMaterialMap = InSkeletalMesh->GetLODInfo(LODInfoIdx)->LODMaterialMap;
					for (int32 SectionIndex = 0; SectionIndex < LODModel.Sections.Num(); ++SectionIndex)
					{
						if (LODMaterialMap.IsValidIndex(SectionIndex) && LODMaterialMap[SectionIndex] != INDEX_NONE)
						{
							if (LODMaterialMap[SectionIndex] > MaterialIndexToRemove)
							{
								--LODMaterialMap[SectionIndex];
							}
						}
					}
				}
			}
		}
	}
}

void FMetaHumanCharacterEditorBuild::DownsizeTexture(TNotNull<class UTexture*> InTexture, int32 InTargetResolution, TNotNull<const ITargetPlatform*> InTargetPlatform)
{
	if (InTargetResolution <= 0)
	{
		return;
	}

	// Update the texture resources to make sure they are valid before the actual Downsize
	InTexture->UpdateResource();

	int32 BeforeSizeX;
	int32 BeforeSizeY;

	if (InTexture->Source.IsValid())
	{
		// When the source is available, use its size
		BeforeSizeX = InTexture->Source.GetSizeX();
		BeforeSizeY = InTexture->Source.GetSizeY();
	}
	else
	{
		// Fallback to the built size (platform data)
		InTexture->GetBuiltTextureSize(InTargetPlatform, BeforeSizeX, BeforeSizeY);
	}

	const FIntPoint BeforeSourceSize = InTexture->Source.GetLogicalSize();

	if (BeforeSizeX > InTargetResolution && BeforeSizeY > InTargetResolution)
	{
		const bool bWasResized = UE::TextureUtilitiesCommon::Experimental::DownsizeTextureSourceData(InTexture, InTargetResolution, InTargetPlatform);

		if (bWasResized)
		{
			// this counts as a re-import so defaults need to be applied
			const bool bIsReimport = true;
			UE::TextureUtilitiesCommon::ApplyDefaultsForNewlyImportedTextures(InTexture, bIsReimport);

			// DownsizeTextureSourceData did the PreEditChange
			InTexture->PostEditChange();

			FTextureCompilingManager::Get().FinishCompilation({ InTexture });
		}
	}
}

USkeletalMesh* FMetaHumanCharacterEditorBuild::MergeHeadAndBody_CreateAsset(
	TNotNull<class USkeletalMesh*> InFaceMesh,
	TNotNull<class USkeletalMesh*> InBodyMesh,
	const FString& InAssetPathAndName,
	ELodUpdateOption InLodUpdateOption,
	UE::MetaHuman::FMergedMeshMapping* OutMeshMapping)
{
	return UE::MetaHuman::Build::MergeHeadAndBody(
		InFaceMesh,
		InBodyMesh,
		nullptr,
		InAssetPathAndName,
		InLodUpdateOption,
		OutMeshMapping);
}

USkeletalMesh* FMetaHumanCharacterEditorBuild::MergeHeadAndBody_CreateTransient(
	TNotNull<USkeletalMesh*> InFaceMesh,
	TNotNull<USkeletalMesh*> InBodyMesh,
	UObject* InOuter,
	ELodUpdateOption InLodUpdateOption,
	UE::MetaHuman::FMergedMeshMapping* OutMeshMapping)
{
	USkeletalMesh* MergedSkelMesh = UE::MetaHuman::Build::MergeHeadAndBody(
		InFaceMesh,
		InBodyMesh,
		InOuter,
		TEXT(""),
		InLodUpdateOption,
		OutMeshMapping);

	return MergedSkelMesh;
}

#undef LOCTEXT_NAMESPACE
