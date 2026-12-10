// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "material/MaterialFactory.h"


namespace Generator
{
	class FFunctionLoader;
}
namespace Mat
{
	class FBakedMaterialFactory : public IMaterialFactory
	{
	public:
		FBakedMaterialFactory(Generator::FFunctionLoader& FunctionLoader);

		virtual void Create(const Mdl::FMaterial& MdlMaterial, const Mat::FParameterMap& Parameters, UMaterial& Material) const override;

		static UMaterialExpression* GetTilingParameter(Generator::FFunctionLoader& FunctionLoader, UMaterial& Material);

	private:
		Generator::FFunctionLoader& FunctionLoader;
	};
}
