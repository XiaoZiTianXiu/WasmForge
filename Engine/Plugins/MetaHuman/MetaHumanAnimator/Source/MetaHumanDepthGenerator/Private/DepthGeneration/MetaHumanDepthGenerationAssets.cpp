// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "MetaHumanDepthGenerationAssets.h"

#include "CoreMinimal.h"
#include "CaptureData.h"
#include "CameraCalibration.h"
#include "ImgMediaSource.h"
#include "LensFile.h"
#include "IAssetTools.h"
#include "AssetToolsModule.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Models/SphericalLensModel.h"
#include "PackageTools.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "OpenCVHelperLocal.h"

DEFINE_LOG_CATEGORY_STATIC(LogMetaHumanDepthGenerationAsset, Log, All);

namespace UE::MetaHuman::Private
{
FString CreateUniqueAssetName(const FString& InOriginalName, const FString& InPackagePath)
{
	IAssetRegistry& AssetRegistry = FModuleManager::GetModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();

	FString AssetName = InOriginalName;
	FString ObjectPathToCheck = InPackagePath / (AssetName + FString(TEXT(".")) + AssetName);
	FAssetData AssetData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(ObjectPathToCheck));

	int32 Counter = 1;
	while (AssetData.IsValid())
	{
		AssetName = InOriginalName + TEXT("_") + FString::FromInt(Counter++);
		ObjectPathToCheck = InPackagePath / (AssetName + FString(TEXT(".")) + AssetName);
		AssetData = AssetRegistry.GetAssetByObjectPath(FSoftObjectPath(ObjectPathToCheck));
	}

	return AssetName;
}

FString CreateUniqueFolderName(const FString& InDesiredFolderPath)
{
	IFileManager& FileManager = IFileManager::Get();

	uint32 Counter = 1;
	FString FolderPath = InDesiredFolderPath;

	static constexpr FStringView Delimiter = TEXT("_");
	while (FileManager.DirectoryExists(*FolderPath))
	{
		FolderPath = InDesiredFolderPath + Delimiter + FString::FromInt(Counter++);
	}

	return FolderPath;
}

TObjectPtr<UCameraCalibration> DuplicateReferenceAsset(TObjectPtr<UCameraCalibration> InReferenceAsset, const FString& InPackagePath)
{
	IAssetTools& AssetTools = FModuleManager::GetModuleChecked<FAssetToolsModule>("AssetTools").Get();

	FString AssetName = CreateUniqueAssetName(InReferenceAsset->GetName(), InPackagePath);

	// Duplicate the asset.
	return Cast<UCameraCalibration>(AssetTools.DuplicateAsset(AssetName, InPackagePath, InReferenceAsset.Get()));
}

bool CreateCalibrationAsset(const FCameraCalibration& InCameraCalibration, const FString& InPackagePath, TObjectPtr<UCameraCalibration> OutCalibrationAsset)
{
	if (!IsValid(OutCalibrationAsset))
	{
		return false;
	}

	const FString ObjectName = InCameraCalibration.CameraType == FCameraCalibration::Depth ?
		FString::Printf(TEXT("%s_Depth_LensFile"), *OutCalibrationAsset->GetName()) :
		FString::Printf(TEXT("%s_%s_RGB_LensFile"), *OutCalibrationAsset->GetName(), *InCameraCalibration.CameraId);

	const FString PackageName = UPackageTools::SanitizePackageName(InPackagePath + TEXT("/") + ObjectName);
	UPackage* Parent = CreatePackage(*PackageName);

	if (!ensureMsgf(Parent, TEXT("Failed to create parent package for the calibration asset")))
	{
		return false;
	}

	FExtendedLensFile CameraCalibration;
	CameraCalibration.Name = InCameraCalibration.CameraId;
	CameraCalibration.IsDepthCamera = InCameraCalibration.CameraType == FCameraCalibration::Depth;
	CameraCalibration.LensFile = NewObject<ULensFile>(Parent, ULensFile::StaticClass(), *ObjectName, OutCalibrationAsset->GetFlags());

	// These a for a non-FIZ camera.
	const float Focus = 0.0f;
	const float Zoom = 0.0f;

	// LensInfo
	CameraCalibration.LensFile->LensInfo.LensModel = USphericalLensModel::StaticClass();
	CameraCalibration.LensFile->LensInfo.LensModelName = FString::Printf(TEXT("Lens"));

	// leave sensor dimensions with default values and de-normalize using VideoDimensions or DepthDimensions
	CameraCalibration.LensFile->LensInfo.ImageDimensions = FIntPoint(InCameraCalibration.ImageSize.X, InCameraCalibration.ImageSize.Y);

	// FocalLengthInfo
	FFocalLengthInfo FocalLengthInfo;
	if (!InCameraCalibration.FocalLengthNormalized.Equals(FVector2D::Zero()))
	{
		FocalLengthInfo.FxFy = InCameraCalibration.FocalLengthNormalized;
	}
	else
	{
		FocalLengthInfo.FxFy = InCameraCalibration.FocalLength / InCameraCalibration.ImageSize;
	}

	// DistortionInfo
	FDistortionInfo DistortionInfo;
	FSphericalDistortionParameters SphericalParameters;

	SphericalParameters.K1 = InCameraCalibration.K1;
	SphericalParameters.K2 = InCameraCalibration.K2;
	SphericalParameters.P1 = InCameraCalibration.P1;
	SphericalParameters.P2 = InCameraCalibration.P2;
	SphericalParameters.K3 = InCameraCalibration.K3;

	USphericalLensModel::StaticClass()->GetDefaultObject<ULensModel>()->ToArray(
		SphericalParameters,
		DistortionInfo.Parameters
	);

	// ImageCenterInfo
	FImageCenterInfo ImageCenterInfo;
	if (!InCameraCalibration.PrincipalPointNormalized.Equals(FVector2D::Zero()))
	{
		ImageCenterInfo.PrincipalPoint = InCameraCalibration.PrincipalPointNormalized;
	}
	else
	{
		ImageCenterInfo.PrincipalPoint = InCameraCalibration.PrincipalPoint / InCameraCalibration.ImageSize;
	}

	// NodalOffset
	FNodalPointOffset NodalPointOffset;
	FTransform Transform;
	Transform.SetFromMatrix(InCameraCalibration.Transform);
	FOpenCVHelperLocal::ConvertOpenCVToUnreal(Transform);
	NodalPointOffset.LocationOffset = Transform.GetLocation();
	NodalPointOffset.RotationOffset = Transform.GetRotation();

	if (InCameraCalibration.Orientation == EMediaOrientation::CW90 ||
		InCameraCalibration.Orientation == EMediaOrientation::CW270)
	{
		Swap(CameraCalibration.LensFile->LensInfo.ImageDimensions.X, CameraCalibration.LensFile->LensInfo.ImageDimensions.Y);
		Swap(CameraCalibration.LensFile->LensInfo.SensorDimensions.X, CameraCalibration.LensFile->LensInfo.SensorDimensions.Y);
		Swap(FocalLengthInfo.FxFy.X, FocalLengthInfo.FxFy.Y);

		FVector2D UnrotatedPrincipalPoint = ImageCenterInfo.PrincipalPoint;
		ImageCenterInfo.PrincipalPoint.X = 1.0 - UnrotatedPrincipalPoint.Y;
		ImageCenterInfo.PrincipalPoint.Y = UnrotatedPrincipalPoint.X;
	}

	CameraCalibration.LensFile->AddDistortionPoint(Focus, Zoom, DistortionInfo, FocalLengthInfo);
	CameraCalibration.LensFile->AddImageCenterPoint(Focus, Zoom, ImageCenterInfo);
	CameraCalibration.LensFile->AddNodalOffsetPoint(Focus, Zoom, NodalPointOffset);

	// Add MetaData
	if (UPackage* AssetPackage = CameraCalibration.LensFile->GetPackage())
	{
#if WITH_METADATA
		AssetPackage->GetMetaData().SetValue(CameraCalibration.LensFile, TEXT("CameraId"), *InCameraCalibration.CameraId);
#endif
	}

	CameraCalibration.LensFile->MarkPackageDirty();
	FAssetRegistryModule::AssetCreated(CameraCalibration.LensFile);

	// Remove previous depth camera calibration if it exists
	int32 NumberOfRemovals = OutCalibrationAsset->CameraCalibrations.RemoveAll([](const FExtendedLensFile& InCameraLensFile)
	{
		return InCameraLensFile.IsDepthCamera;
	});

	if (NumberOfRemovals != 0)
	{
		UE_LOGF(LogMetaHumanDepthGenerationAsset, Warning, "Removed the previous depth camera calibration data");
	}

	OutCalibrationAsset->CameraCalibrations.Add(MoveTemp(CameraCalibration));

	return true;
}

void SaveDepthProcessCreatedAssets(const FString& InAssetPath)
{
	IAssetRegistry& AssetRegistry = FModuleManager::GetModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();

	TArray<FAssetData> AssetsData;
	AssetRegistry.GetAssetsByPath(FName{ *InAssetPath }, AssetsData, true, false);

	if (AssetsData.IsEmpty())
	{
		return;
	}

	TArray<UPackage*> Packages;
	for (const FAssetData& AssetData : AssetsData)
	{
		UPackage* Package = AssetData.GetAsset()->GetPackage();
		if (!Packages.Contains(Package))
		{
			Packages.Add(Package);
		}
	}

	UEditorLoadingAndSavingUtils::SavePackages(Packages, true);
}

} // namespace UE::MetaHuman::Private
