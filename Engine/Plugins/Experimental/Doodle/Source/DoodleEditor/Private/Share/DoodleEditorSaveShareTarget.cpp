// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "DoodleEditorSaveShareTarget.h"
#include "AssetToolsModule.h"
#include "ContentBrowserItemPath.h"
#include "ContentBrowserModule.h"
#include "DoodleEditorSettings.h"
#include "DoodleEditorStyle.h"
#include "EditorDirectories.h"
#include "Engine/Texture2D.h"
#include "HAL/PlatformProcess.h"
#include "IAssetTools.h"
#include "IContentBrowserSingleton.h"
#include "Misc/DateTime.h"
#include "Misc/DoodleEditorCaptureFunctions.h"
#include "Misc/PackageName.h"
#include "Modules/ModuleManager.h"
#include "Share/DoodleEditorShareRequest.h"
#include "Share/DoodleEditorShareTarget.h"
#include "Share/DoodleEditorShareTargetRegistry.h"
#include "Styling/SlateIconFinder.h"

#define LOCTEXT_NAMESPACE "DoodleEditorSaveShareTarget"

namespace UE::Doodle
{

FShareTargetMetadata FShareTargetSaveAsTexture2D::GetMetadata() const
{
	return
		{
			.Name        = "SaveAsTexture2D",
			.DisplayName = LOCTEXT("SaveToTextureDisplayName", "Save as Texture 2D asset"),
			.ToolTip     = LOCTEXT("SaveToTextureTooltip", "Saves the drawing as a Texture 2D asset"),
			.Icon        = FSlateIconFinder::FindIconForClass(UTexture2D::StaticClass()),
			.Category    = EShareTargetCategory::General,
		};
}

bool FShareTargetSaveAsTexture2D::IsCompatible(const FShareRequest& InRequest) const
{
	if (!FAssetToolsModule::GetModule().Get().IsAssetClassSupported(UTexture2D::StaticClass()))
	{
		return false;
	}

	const UDoodleEditorSettings* const Settings = GetDefault<UDoodleEditorSettings>();
	return Settings && CanCaptureScene(InRequest.GetContext(), Settings->GetCaptureSceneOptions());
}

bool FShareTargetSaveAsTexture2D::Share(const FShareRequest& InRequest)
{
	const UDoodleEditorSettings* const Settings = GetDefault<UDoodleEditorSettings>();
	if (!Settings)
	{
		return false;
	}

	IContentBrowserSingleton& ContentBrowser = FModuleManager::LoadModuleChecked<FContentBrowserModule>("ContentBrowser").Get();

	FSaveAssetDialogConfig SaveAssetDialogConfig;
	SaveAssetDialogConfig.DefaultPath = ContentBrowser.GetInitialPathToSaveAsset(FContentBrowserItemPath(Settings->GetCaptureAssetOutputPath(), EContentBrowserPathType::Internal)).GetInternalPathString();
	SaveAssetDialogConfig.DefaultAssetName = TEXT("T_") + FDateTime::UtcNow().ToString(TEXT("%Y%m%d%H%M%S_")) + FPlatformProcess::UserName();
	SaveAssetDialogConfig.AssetClassNames.Add(UTexture2D::StaticClass()->GetClassPathName());

	const FString ObjectPath = ContentBrowser.CreateModalSaveAssetDialog(SaveAssetDialogConfig);
	if (ObjectPath.IsEmpty())
	{
		return false;
	}

	const FString PackageName = FPackageName::ObjectPathToPackageName(ObjectPath);
	const FString PackagePath = FPackageName::GetLongPackagePath(PackageName);
	FEditorDirectories::Get().SetLastDirectory(ELastDirectory::NEW_ASSET, PackagePath);

	return UE::Doodle::CaptureScene(InRequest.GetContext(),
		[&PackagePath, AssetName=FPackageName::GetShortName(PackageName)](FImageView InImageView)->bool
		{
			return SaveImageAsTexture(InImageView, PackagePath, AssetName);
		}, Settings->GetCaptureSceneOptions());
}

FShareTargetMetadata FShareTargetSaveAsPNG::GetMetadata() const
{
	return
		{
			.Name        = "SaveAsPNG",
			.DisplayName = LOCTEXT("SaveToImageFileDisplayName", "Save as PNG"),
			.ToolTip     = LOCTEXT("SaveToImageFileTooltip", "Saves the drawing as a PNG file"),
			.Icon        = FSlateIcon(FEditorStyle::Get().GetStyleSetName(), "DoodleEditor.SaveImage"),
			.Category    = EShareTargetCategory::General,
		};
}

bool FShareTargetSaveAsPNG::IsCompatible(const FShareRequest& InRequest) const
{
	const UDoodleEditorSettings* const Settings = GetDefault<UDoodleEditorSettings>();
	return Settings && CanCaptureScene(InRequest.GetContext(), Settings->GetCaptureSceneOptions());
}

bool FShareTargetSaveAsPNG::Share(const FShareRequest& InRequest)
{
	const UDoodleEditorSettings* const Settings = GetDefault<UDoodleEditorSettings>();
	if (!Settings)
	{
		return false;
	}

	return UE::Doodle::CaptureScene(InRequest.GetContext(), 
		[OutputPath=Settings->GetCapturePngOutputPath()](FImageView InImageView)->bool
		{
			return SaveImageAsPNG(InImageView, OutputPath, {});
		}, Settings->GetCaptureSceneOptions());
}

} // UE::Doodle

#undef LOCTEXT_NAMESPACE
