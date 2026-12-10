// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Views/Details/DisplayClusterConfiguratorBaseDetailCustomization.h"

#include "CoreMinimal.h"
#include "Types/SlateEnums.h"

class ADisplayClusterRootActor;
class FReply;
class IDetailCategoryBuilder;
class IDetailLayoutBuilder;
class IPropertyHandle;
class SWidget;
class SSearchableComboBox;


class FDisplayClusterRootActorDetailsCustomization final : public FDisplayClusterConfiguratorBaseDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance();

	~FDisplayClusterRootActorDetailsCustomization();


	// IDetailCustomization interface
	virtual void CustomizeDetails(IDetailLayoutBuilder& InLayoutBuilder) override;
	// End IDetailCustomization interface

private:
	TSharedRef<SWidget> CreateCustomNodeIdWidget();
	bool RebuildNodeIdOptionsList();
	void UpdateNodeIdSelection();

	void OnNodeIdSelected(TSharedPtr<FString> NodeId, ESelectInfo::Type SelectInfo);
	FText GetSelectedNodeIdText() const;
	TSharedRef<SWidget> CreateComboWidget(TSharedPtr<FString> InItem);

	void OnForcePropertyWindowRebuild(UObject* Object);

	/** Opens the bloom media dialog on the configuration being edited. */
	FReply OnConfigureBloomMediaClicked();

private:
	FDelegateHandle ForcePropertyWindowRebuildHandle;

	TSharedPtr<IPropertyHandle> PreviewNodeIdHandle;

	TArray<TSharedPtr<FString>> NodeIdOptions;
	TSharedPtr<FString> NodeIdOptionNone;
	TSharedPtr<SSearchableComboBox> NodeIdComboBox;

	bool bMultipleObjectsSelected;
};
