// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "generator/MaterialExpressionConnection.h"
#include "material/MaterialFactory.h"


namespace Generator
{
	class FFunctionLoader;
}
namespace Mat
{
	class FCarpaintMaterialFactory : public IMaterialFactory
	{
	public:
		FCarpaintMaterialFactory(Generator::FFunctionLoader& FunctionLoader);

		virtual void Create(const Mdl::FMaterial& MdlMaterial, const Mat::FParameterMap& Parameters, UMaterial& Material) const override;

	private:
		TTuple<UMaterialExpression*, int> CreateFlakes(const Mdl::FMaterial&     MdlMaterial,
		                                               const Mat::FParameterMap& Parameters,
		                                               UMaterialExpression*      ThetaAngles,
		                                               UMaterialExpression*      Tiling,
		                                               UMaterial&                OutMaterial) const;

	private:
		mutable Generator::FMaterialExpressionConnectionList Inputs;
		Generator::FFunctionLoader&                          FunctionLoader;
	};
}
