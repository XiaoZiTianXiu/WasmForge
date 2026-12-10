// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once


#include "MuR/ManagedPointer.h"
#include "TextureAdapter.generated.h"


namespace UE::Mutable
{
	struct FMaterialAdapter;

	namespace Private
	{
		class FImage;
		class CodeRunner;
	}


	USTRUCT()
	struct FTextureAdapter
	{
		GENERATED_BODY()
		
		friend Private::CodeRunner;
		friend FMaterialAdapter;

		FTextureAdapter();
		
		FTextureAdapter(const FTextureAdapter& Other);
		
		FTextureAdapter(FTextureAdapter&& Other) = delete;

		FTextureAdapter& operator=(const FTextureAdapter& Other);
		
		FTextureAdapter& operator=(FTextureAdapter&& Other) = delete;
		
	private:
		Private::TManagedPtr<Private::FImage> Image;
	};
}
