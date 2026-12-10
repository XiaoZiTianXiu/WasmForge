// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "UObject/ObjectMacros.h"
#include "Materials/MaterialExpressionTextureSampleParameter.h"
#include "MaterialExpressionTextureSampleParameter2DArray.generated.h"

UCLASS(collapsecategories, hidecategories = Object, MinimalAPI)
class UMaterialExpressionTextureSampleParameter2DArray : public UMaterialExpressionTextureSampleParameter
{
	GENERATED_BODY()

public:

#if WITH_EDITOR
	// Begin UMaterialExpression Interface
	virtual void GetCaption(TArray<FString>& OutCaptions) const override;
	virtual void Build(MIR::FEmitter& Emitter) override;
	virtual int32 Compile(class FMaterialCompiler* Compiler, int32 OutputIndex) override;
	// End UMaterialExpression Interface
#endif

	// Begin UMaterialExpressionTextureSampleParameter Interface
#if WITH_EDITOR
	virtual bool TextureIsValid( UTexture* InTexture, FString& OutMessage) override;
#endif
	virtual bool IsAllowedIn(const UObject* MaterialOrFunction) const override;
	virtual const TCHAR* GetRequirements();
	// End UMaterialExpressionTextureSampleParameter Interface

#if WITH_EDITOR
	// Begin UMaterialExpressionTextureBase Interface
	virtual bool IsAllowedTextureAsset(const FAssetData& AssetData) const override;
	// End UMaterialExpressionTextureBase Interface
#endif // WITH_EDITOR
};