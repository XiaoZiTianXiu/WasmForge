// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#include "CalibrationPointArucosForWallDetailsRow.h"
#include "CameraCalibrationCoreEditorModule.h"
#include "LedWallCalibrationEditorLog.h"
#include "Misc/App.h"
#include "Modules/ModuleManager.h"

#define LOCTEXT_NAMESPACE "LedWallCalibrationEditor"

DEFINE_LOG_CATEGORY(LogLedWallCalibrationEditor);

class FLedWallCalibrationEditorModule : public IModuleInterface
{
public:

	virtual void StartupModule() override
	{
#if WITH_OPENCV
		if (FApp::CanEverRender())
		{
			CalibrationPointArucosForWallDetailsRow = MakeShared<FCalibrationPointArucosForWallDetailsRow>();

			FCameraCalibrationCoreEditorModule& CameraCalibrationCoreEditorModule
				= FModuleManager::Get().LoadModuleChecked<FCameraCalibrationCoreEditorModule>("CameraCalibrationCoreEditor");

			CameraCalibrationCoreEditorModule.RegisterCalibrationPointDetailsRow(CalibrationPointArucosForWallDetailsRow);
		}
#endif //WITH_OPENCV
	}

	virtual void ShutdownModule() override
	{
#if WITH_OPENCV
		if (FApp::CanEverRender())
		{
			FCameraCalibrationCoreEditorModule& CameraCalibrationCoreEditorModule
				= FModuleManager::Get().LoadModuleChecked<FCameraCalibrationCoreEditorModule>("CameraCalibrationCoreEditor");

			CameraCalibrationCoreEditorModule.UnregisterCalibrationPointDetailsRow(CalibrationPointArucosForWallDetailsRow);
		}
#endif //WITH_OPENCV
	}

private:

	TSharedPtr<FCalibrationPointArucosForWallDetailsRow> CalibrationPointArucosForWallDetailsRow;
};


#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FLedWallCalibrationEditorModule, LedWallCalibrationEditor)
