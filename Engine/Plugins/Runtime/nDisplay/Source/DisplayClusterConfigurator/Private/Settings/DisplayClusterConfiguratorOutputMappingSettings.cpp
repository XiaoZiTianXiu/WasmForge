// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Settings/DisplayClusterConfiguratorOutputMappingSettings.h"

#include "CoreGlobals.h"
#include "DisplayClusterConfiguratorLog.h"
#include "Misc/ConfigCacheIni.h"

namespace UE::DisplayClusterConfigurator::OutputMappingSettings::Private
{
	/** Section the Output Mapping view used to read and write by hand */
	const TCHAR* const LegacySection = TEXT("nDisplay.OutputMapping");

	bool ReadLegacyBool(const TCHAR* Key, bool& OutValue)
	{
		return GConfig->GetBool(LegacySection, Key, OutValue, GEditorPerProjectIni);
	}

	bool ReadLegacyInt(const TCHAR* Key, int32& OutValue)
	{
		return GConfig->GetInt(LegacySection, Key, OutValue, GEditorPerProjectIni);
	}

	bool ReadLegacyFloat(const TCHAR* Key, float& OutValue)
	{
		return GConfig->GetFloat(LegacySection, Key, OutValue, GEditorPerProjectIni);
	}
}

#if WITH_EDITOR
void UDisplayClusterConfiguratorOutputMappingSettings::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);

	// The Settings window saves on its own; script edits only reach the ini through this
	SaveConfig();
}
#endif

void UDisplayClusterConfiguratorOutputMappingSettings::MigrateLegacySettings()
{
	using namespace UE::DisplayClusterConfigurator::OutputMappingSettings::Private;

	UDisplayClusterConfiguratorOutputMappingSettings* Settings = GetMutableDefault<UDisplayClusterConfiguratorOutputMappingSettings>();
	if (GConfig == nullptr || Settings == nullptr)
	{
		return;
	}

	bool bFound = false;

	FDisplayClusterOutputMappingCanvasSettings& Canvas = Settings->CanvasSettings;
	bFound |= ReadLegacyBool(TEXT("OutputMappingSettings.bShowRuler"), Canvas.bShowRuler);
	bFound |= ReadLegacyBool(TEXT("OutputMappingSettings.bShowWindowInfo"), Canvas.bShowWindowInfo);
	bFound |= ReadLegacyBool(TEXT("OutputMappingSettings.bShowWindowCornerImage"), Canvas.bShowWindowCornerImage);
	bFound |= ReadLegacyBool(TEXT("OutputMappingSettings.bShowOutsideViewports"), Canvas.bShowOutsideViewports);
	bFound |= ReadLegacyBool(TEXT("OutputMappingSettings.bAllowClusterItemOverlap"), Canvas.bAllowClusterItemOverlap);
	bFound |= ReadLegacyBool(TEXT("OutputMappingSettings.bKeepClusterNodesInHosts"), Canvas.bKeepClusterNodesInHosts);
	bFound |= ReadLegacyBool(TEXT("OutputMappingSettings.bLockViewports"), Canvas.bLockViewports);
	bFound |= ReadLegacyBool(TEXT("OutputMappingSettings.bLockClusterNodes"), Canvas.bLockClusterNodes);
	bFound |= ReadLegacyBool(TEXT("OutputMappingSettings.bTintSelectedViewports"), Canvas.bTintSelectedViewports);
	bFound |= ReadLegacyFloat(TEXT("OutputMappingSettings.ViewScale"), Canvas.ViewScale);

	FDisplayClusterHostArrangementSettings& Arrangement = Settings->HostArrangementSettings;
	int32 ArrangementType = 0;
	// The old key was saved with this spelling
	if (ReadLegacyInt(TEXT("HostArrangementSettings.ArrnagementType"), ArrangementType))
	{
		bFound = true;
		if (ArrangementType >= 0 && ArrangementType <= static_cast<int32>(EDisplayClusterHostArrangementType::Grid))
		{
			Arrangement.ArrangementType = static_cast<EDisplayClusterHostArrangementType>(ArrangementType);
		}
	}
	bFound |= ReadLegacyFloat(TEXT("HostArrangementSettings.WrapThreshold"), Arrangement.WrapThreshold);
	bFound |= ReadLegacyInt(TEXT("HostArrangementSettings.GridSize"), Arrangement.GridSize);

	FDisplayClusterNodeAlignmentSettings& Alignment = Settings->NodeAlignmentSettings;
	bFound |= ReadLegacyInt(TEXT("NodeAlignmentSettings.SnapProximity"), Alignment.SnapProximity);
	bFound |= ReadLegacyInt(TEXT("NodeAlignmentSettings.AdjacentEdgesSnapPadding"), Alignment.AdjacentEdgesSnapPadding);
	bFound |= ReadLegacyBool(TEXT("NodeAlignmentSettings.bSnapAdjacentEdges"), Alignment.bSnapAdjacentEdges);
	bFound |= ReadLegacyBool(TEXT("NodeAlignmentSettings.bSnapSameEdges"), Alignment.bSnapSameEdges);

	if (!bFound)
	{
		return;
	}

	GConfig->EmptySection(LegacySection, GEditorPerProjectIni);
	Settings->SaveConfig();
	GConfig->Flush(false, GEditorPerProjectIni);

	UE_LOGF(DisplayClusterConfiguratorLog, Log, "Moved the Output Mapping settings from [%ls] to %ls", LegacySection, *Settings->GetClass()->GetPathName());
}
