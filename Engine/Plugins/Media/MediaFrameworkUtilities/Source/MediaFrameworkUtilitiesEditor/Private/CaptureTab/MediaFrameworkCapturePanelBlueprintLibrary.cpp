// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "CaptureTab/MediaFrameworkCapturePanelBlueprintLibrary.h"
#include "CaptureTab/SMediaFrameworkCapture.h"
#include "GameFramework/Actor.h"
#include "MediaFrameworkUtilitiesEditorModule.h"

#define LOCTEXT_NAMESPACE "MediaFrameworkUtilities"

void UMediaFrameworkCapturePanel::StartCapture()
{
	TSharedPtr<SMediaFrameworkCapture> Panel = SMediaFrameworkCapture::GetPanelInstance();
	if (Panel.IsValid())
	{
		Panel->EnabledCapture(true);
	}
}

void UMediaFrameworkCapturePanel::StopCapture()
{
	TSharedPtr<SMediaFrameworkCapture> Panel = SMediaFrameworkCapture::GetPanelInstance();
	if (Panel.IsValid())
	{
		Panel->EnabledCapture(false);
	}
}

void UMediaFrameworkCapturePanel::EmptyRenderTargetCapture()
{
	TSharedPtr<SMediaFrameworkCapture> Panel = SMediaFrameworkCapture::GetPanelInstance();
	if (Panel.IsValid())
	{
		UMediaFrameworkWorldSettingsAssetUserData* UserData = Panel->FindOrAddMediaFrameworkAssetUserData();
		if (UserData)
		{
			UserData->RenderTargetCaptures.Empty();
		}
	}
}

void UMediaFrameworkCapturePanel::AddRenderTargetCapture(UMediaOutput* MediaOutput, UTextureRenderTarget2D* RenderTarget, FMediaCaptureOptions CaptureOptions)
{
	if (MediaOutput == nullptr || RenderTarget == nullptr)
	{
		UE_LOGF(LogMediaFrameworkUtilitiesEditor, Warning, "Invalid media output or render target.");
		return;
	}

	TSharedPtr<SMediaFrameworkCapture> Panel = SMediaFrameworkCapture::GetPanelInstance();
	if (Panel.IsValid())
	{
		UMediaFrameworkWorldSettingsAssetUserData* UserData = Panel->FindOrAddMediaFrameworkAssetUserData();
		if (UserData)
		{
			FMediaFrameworkCaptureRenderTargetCameraOutputInfo Data;
			Data.MediaOutput = MediaOutput;
			Data.RenderTarget = RenderTarget;
			Data.CaptureOptions = CaptureOptions;
			UserData->RenderTargetCaptures.Add(Data);
		}
	}
}

void UMediaFrameworkCapturePanel::EmptyViewportCapture()
{
	TSharedPtr<SMediaFrameworkCapture> Panel = SMediaFrameworkCapture::GetPanelInstance();
	if (Panel.IsValid())
	{
		UMediaFrameworkWorldSettingsAssetUserData* UserData = Panel->FindOrAddMediaFrameworkAssetUserData();
		if (UserData)
		{
			UserData->ViewportCaptures.Empty();
		}
	}
}

void UMediaFrameworkCapturePanel::AddViewportCapture(UMediaOutput* MediaOutput, AActor* Camera, FMediaCaptureOptions CaptureOptions, EViewModeIndex ViewMode)
{
	if (MediaOutput == nullptr || Camera == nullptr)
	{
		UE_LOGF(LogMediaFrameworkUtilitiesEditor, Warning, "Invalid media output or camera actor.");
		return;
	}

	TSharedPtr<SMediaFrameworkCapture> Panel = SMediaFrameworkCapture::GetPanelInstance();
	if (Panel.IsValid())
	{
		UMediaFrameworkWorldSettingsAssetUserData* UserData = Panel->FindOrAddMediaFrameworkAssetUserData();
		if (UserData)
		{
			FMediaFrameworkCaptureCameraViewportCameraOutputInfo Data;
			Data.MediaOutput = MediaOutput;
			Data.Cameras.Add(Camera);
			Data.CaptureOptions = CaptureOptions;
			Data.ViewMode = ViewMode;
			UserData->ViewportCaptures.Emplace(MoveTemp(Data));
		}
	}
}


void UMediaFrameworkCapturePanel::SetCurrentViewportCapture(UMediaOutput* MediaOutput, FMediaCaptureOptions CaptureOptions, EViewModeIndex ViewMode)
{
	TSharedPtr<SMediaFrameworkCapture> Panel = SMediaFrameworkCapture::GetPanelInstance();
	if (Panel.IsValid())
	{
		UMediaFrameworkWorldSettingsAssetUserData* UserData = Panel->FindOrAddMediaFrameworkAssetUserData();
		if (UserData)
		{
			UserData->CurrentViewportMediaOutput.MediaOutput = MediaOutput;
			UserData->CurrentViewportMediaOutput.CaptureOptions = CaptureOptions;
			UserData->CurrentViewportMediaOutput.ViewMode = ViewMode;
		}
	}
}


UMediaFrameworkCapturePanel* UMediaFrameworkCapturePanelBlueprintLibrary::GetMediaCapturePanel()
{
	return GetMutableDefault<UMediaFrameworkCapturePanel>();
}

#undef LOCTEXT_NAMESPACE
