// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuT/NodeMaterial.h"

#include "Containers/Map.h"
#include "MuR/Material.h"
#include "MuR/Ptr.h"
#include "MuT/NodeImage.h"
#include "MuT/NodeMaterialObject.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{
	/** Converts a Material Object into a Mutable Material. */
	class NodeMaterialConvert : public NodeMaterial
	{
	public:
		Ptr<NodeMaterialObject> Object;

		/** Image parameters of the Material that have to be compiled as Mutable images. */
		TMap<FParameterKey, Ptr<NodeImage>> ImageParametersToCompile;

		// Node interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:
		/** Forbidden. Manage with the Ptr<> template. */
		virtual ~NodeMaterialConvert() override = default;

	private:
		static UE_API FNodeType StaticType;
	};
}


#undef UE_API
