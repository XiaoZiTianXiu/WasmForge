// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuT/NodeMaterialObject.h"

#include "MuR/Ptr.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{
	class NodeMaterialObjectParameter : public NodeMaterialObject
	{
	public:
		/** Name of the parameter */
		FString Name;

		/** User provided ID to identify the parameter. */
		FString UID;

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:
		/** Forbidden. Manage with the Ptr<> template. */
		virtual ~NodeMaterialObjectParameter() override = default;

	private:
		static UE_API FNodeType StaticType;
	};
}


#undef UE_API
