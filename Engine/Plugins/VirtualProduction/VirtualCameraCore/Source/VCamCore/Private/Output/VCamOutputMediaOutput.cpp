// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Output/VCamOutputMediaOutput.h"

UVCamOutputMediaOutput::UVCamOutputMediaOutput()
{
	DisplayType = EViewportWidgetOverlay_DisplayType::PostProcessWithBlendMaterial;
}

void UVCamOutputMediaOutput::OnActivate()
{
	StartCapturing();
	Super::OnActivate();
}

void UVCamOutputMediaOutput::OnDeactivate()
{
	StopCapturing();
	Super::OnDeactivate();
}

void UVCamOutputMediaOutput::StartCapturing()
{
	if (OutputConfig)
	{
		MediaCapture = OutputConfig->CreateMediaCapture();
		if (MediaCapture)
		{
			FMediaCaptureOptions Options;
			Options.ResizeMethod = EMediaCaptureResizeMethod::ResizeSource;

			if (FinalOutputRenderTarget)
			{
				MediaCapture->CaptureTextureRenderTarget2D(FinalOutputRenderTarget, Options);
			}
			else
			{
				TSharedPtr<FSceneViewport> SceneViewport = GetTargetSceneViewport();
				if (SceneViewport.IsValid())
				{
					MediaCapture->CaptureSceneViewport(SceneViewport, Options);
				}
				else
				{
					UE_LOGF(LogVCamOutputProvider, Warning, "MediaOutput mode - failed to find valid SceneViewport");
				}
			}
		}
		else
		{
			UE_LOGF(LogVCamOutputProvider, Warning, "MediaOutput mode - failed to create MediaCapture");
		}
	}
	else
	{
		UE_LOGF(LogVCamOutputProvider, Warning, "MediaOutput mode - missing valid OutputConfig");
	}
}

void UVCamOutputMediaOutput::StopCapturing()
{
	if (MediaCapture)
	{
		MediaCapture->StopCapture(false);
		MediaCapture->ConditionalBeginDestroy();
		MediaCapture = nullptr;
	}
}

#if WITH_EDITOR
void UVCamOutputMediaOutput::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	FProperty* Property = PropertyChangedEvent.MemberProperty;

	if (Property && PropertyChangedEvent.ChangeType != EPropertyChangeType::Interactive)
	{
		static FName NAME_OutputConfig = GET_MEMBER_NAME_CHECKED(UVCamOutputMediaOutput, OutputConfig);

		if ((Property->GetFName() == NAME_OutputConfig))
		{
			if (IsActive())
			{
				SetActive(false);
				SetActive(true);
			}
		}
	}

	Super::PostEditChangeProperty(PropertyChangedEvent);
}
#endif
