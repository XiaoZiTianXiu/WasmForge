// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.


#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Materials/MaterialExpressionTextureSampleParameter.h"
#include "MaterialExpressionTextureSampleParameterCubeArray.generated.h"

class UTexture;

UCLASS(collapsecategories, hidecategories = Object, MinimalAPI)
class UMaterialExpressionTextureSampleParameterCubeArray : public UMaterialExpressionTextureSampleParameter
{
	GENERATED_BODY()

public:

#if WITH_EDITOR
	//~ Begin UMaterialExpression Interface
	virtual void GetCaption(TArray<FString>& OutCaptions) const override;
	virtual int32 Compile(class FMaterialCompiler* Compiler, int32 OutputIndex) override;
	//~ End UMaterialExpression Interface
#endif // WITH_EDITOR

	//~ Begin UMaterialExpressionTextureSampleParameter Interface
#if WITH_EDITOR
	virtual bool TextureIsValid(UTexture* InTexture, FString& OutMessage) override;
#endif // WITH_EDITOR
	virtual const TCHAR* GetRequirements();
	//~ End UMaterialExpressionTextureSampleParameter Interface

#if WITH_EDITOR
	//~ Begin UMaterialExpressionTextureBase Interface
	virtual bool IsAllowedTextureAsset(const FAssetData& AssetData) const override;
	//~ End UMaterialExpressionTextureBase Interface
#endif // WITH_EDITOR
};
