// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "Input/Reply.h"
#include "IDetailCustomization.h"

class IDetailLayoutBuilder;
class AWorldPartitionHLOD;

class FWorldPartitionHLODDetailsCustomization : public IDetailCustomization
{
public:
	/** Makes a new instance of this detail layout class for a specific detail view requesting it */
	static TSharedRef<IDetailCustomization> MakeInstance();

protected:
	FWorldPartitionHLODDetailsCustomization()
	{}

private:
	/** IDetailCustomization interface */
	virtual void CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder) override;

	TArray<AWorldPartitionHLOD*> GetSelectedHLODActors() const;

	bool CanBuildHLOD() const;
	FReply OnBuildHLOD();
	FReply OnForceBuildHLOD();
	FReply OnBuildHLODInternal(bool bForceBuild);

	static bool CanExportHLODAssets(const AWorldPartitionHLOD* HLODActor);
	bool CanExportAssets() const;
	FReply OnExportAssets();

	bool CanCompareHLOD() const;
	FReply OnCompareHLOD();

private:
	TArray<TWeakObjectPtr<UObject>> SelectedObjects;
};
