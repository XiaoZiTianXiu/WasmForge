// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuT/NodeBool.h"
#include "MuT/NodeMaterialObject.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{
	/** Selects an engine material from two options with a boolean condition. */
	class NodeMaterialObjectConditional : public NodeMaterialObject
	{
	public:

		/** Boolean expression that picks between True and False. */
		Ptr<NodeBool> Condition;

		/** Option selected when Condition is true. An empty option is a null material. */
		Ptr<NodeMaterialObject> True;

		/** Option selected when Condition is false. An empty option is a null material. */
		Ptr<NodeMaterialObject> False;

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		virtual ~NodeMaterialObjectConditional() override = default;

	private:

		static UE_API FNodeType StaticType;
	};
}


#undef UE_API
