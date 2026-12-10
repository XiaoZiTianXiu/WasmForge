// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Delegates/Delegate.h"
#include "IDetailCustomization.h"
#include "Templates/SharedPointer.h"
#include "UObject/WeakObjectPtr.h"
#include "UObject/WeakObjectPtrTemplates.h"

class FReply;
class UAvaShapeDynamicMeshBase;
enum class ECheckBoxState : uint8;

/** Used to create the details materials meshes widget and export to StaticMesh */
class FAvaMeshesDetailCustomization : public IDetailCustomization
{
public:
	static TSharedRef<IDetailCustomization> MakeInstance()
	{
		return MakeShared<FAvaMeshesDetailCustomization>();
	}

	//~ Begin IDetailCustomization
	virtual void CustomizeDetails(IDetailLayoutBuilder& InDetailBuilder) override;
	//~ End IDetailCustomization

protected:
	static const FLazyName AutoUpdateTextureMetadata;

	/** Enable or disable the button when selected object is not compatible */
	bool CanConvertToStaticMesh() const;

	/** Handler when the convert button is clicked */
	FReply OnConvertToStaticMeshClicked();

	bool CanSizeToTexture() const;
	FReply OnSizeToTextureClicked();
	ECheckBoxState OnIsAutoSizeToTextureChecked() const;
	void OnTexturePropertyChanged();
	void OnAutoSizeToTextureStateChanged(ECheckBoxState InState);
	void ApplySizeToTexture(UAvaShapeDynamicMeshBase* InMeshGenerator);

	TArray<TWeakObjectPtr<UAvaShapeDynamicMeshBase>> MeshGeneratorsWeak;
};