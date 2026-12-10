// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/ContainersFwd.h"
#include "Exporters/Exporter.h"
#include "Templates/SharedPointer.h"

class UAvaOutlinerClipboardData;
class AActor;
class FAvaOutliner;

/** Handles exporting the given Copied Actors' Outliner Data to String Text */
class FAvaOutlinerExporter
{
public:
	explicit FAvaOutlinerExporter(const TSharedRef<FAvaOutliner>& InAvaOutliner);

	void ExportText(FString& InOutCopiedData, TConstArrayView<AActor*> InCopiedActors);

private:
	UAvaOutlinerClipboardData* CreateClipboardData(TConstArrayView<AActor*> InCopiedActors);

	TWeakPtr<FAvaOutliner> AvaOutlinerWeak;
};
