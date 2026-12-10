// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreMinimal.h"
#include "SlateFwd.h"
#include "IDetailCustomization.h"
#include "WorldPartition/WorldPartition.h"

class IDetailLayoutBuilder;

enum class ECheckBoxState : uint8;

class FWorldPartitionDetails : public IDetailCustomization
{
public:
	/** Makes a new instance of this detail layout class for a specific detail view requesting it */
	static TSharedRef<IDetailCustomization> MakeInstance();

	~FWorldPartitionDetails();

protected:
	FWorldPartitionDetails()
	{}

private:
	/** IDetailCustomization interface */
	virtual void PendingDelete() override;
	virtual void CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder) override;
	virtual void CustomizeDetails(const TSharedPtr<IDetailLayoutBuilder>& InDetailBuilder) override;

	// Callback for changes in the world partition enable streaming.
	void HandleWorldPartitionEnableStreamingChanged(ECheckBoxState InCheckState);

	// Callback for changes in the world partition runtime hash class.
	void HandleWorldPartitionRuntimeHashClassChanged(const UClass* InRuntimeHashClass);

	// Rebuilds the layout when the runtime hash changes from any path, such as scripts or undo.
	void OnWorldPartitionChanged(UWorld* InWorld);

	TWeakPtr<IDetailLayoutBuilder> DetailBuilderWeakPtr;
	TWeakObjectPtr<UWorldPartition> WorldPartition;
	const UClass* RuntimeHashClass;
};