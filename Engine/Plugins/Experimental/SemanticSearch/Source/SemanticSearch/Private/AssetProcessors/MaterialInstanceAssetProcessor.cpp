// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "AssetProcessors/MaterialInstanceAssetProcessor.h"

#include "AssetProcessors/AssetProcessorUtils.h"

#include "AssetRegistry/AssetData.h"
#include "Materials/MaterialInstance.h"

namespace UE::SemanticSearch::Private
{

FMaterialInstanceProcessor::FMaterialInstanceProcessor() = default;

UClass& FMaterialInstanceProcessor::GetSupportedClass() const
{
	return *UMaterialInstance::StaticClass();
}

bool FMaterialInstanceProcessor::SupportDerivedClasses() const
{
	return true;
}

TSharedPtr<FJsonObject> FMaterialInstanceProcessor::GetMetadata(const TSharedRef<const FAssetData>& InAsset) const
{
	TSharedPtr<FJsonObject> Metadata = MakeShared<FJsonObject>();

	static const FName ParentTag(TEXT("Parent"));
	SetMetadata(Metadata, InAsset, ParentTag, TEXTVIEW("Parent"));

	static const FName HasSceneColorTag(TEXT("HasSceneColor"));
	SetMetadata(Metadata, InAsset, HasSceneColorTag, TEXTVIEW("Has Scene Color"));

	static const FName HasPerInstanceRandomTag(TEXT("HasPerInstanceRandom"));
	SetMetadata(Metadata, InAsset, HasPerInstanceRandomTag, TEXTVIEW("Has Per Instance Random"));

	static const FName HasPerInstanceCustomDataTag(TEXT("HasPerInstanceCustomData"));
	SetMetadata(Metadata, InAsset, HasPerInstanceCustomDataTag, TEXTVIEW("Has Per Instance Custom Data"));

	static const FName HasVertexInterpolatorTag(TEXT("HasVertexInterpolator"));
	SetMetadata(Metadata, InAsset, HasVertexInterpolatorTag, TEXTVIEW("Has Vertex Interpolator"));

	return Metadata;
}

}
