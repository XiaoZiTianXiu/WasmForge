// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuT/NodeMaterialObject.h"
#include "MuT/NodeScalar.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{
	/** Selects an engine material from a list of options with an enum parameter. */
	class NodeMaterialObjectSwitch : public NodeMaterialObject
	{
	public:

		/** Enum parameter that selects the option. */
		Ptr<NodeScalar> Parameter;

		/** Options, indexed by the enum value. An empty option is a null material. */
		TArray<Ptr<NodeMaterialObject>> Options;

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		virtual ~NodeMaterialObjectSwitch() override = default;

	private:

		static UE_API FNodeType StaticType;
	};
}


#undef UE_API
