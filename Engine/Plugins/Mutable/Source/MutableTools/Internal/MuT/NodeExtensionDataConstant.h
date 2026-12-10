// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuT/NodeExtensionData.h"

#include "MuR/PassthroughObject.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{

	//! Node that outputs a constant ExtensionData
	//! \ingroup model
	class NodeExtensionDataConstant : public NodeExtensionData
	{
	public:
		PASSTHROUGH_ID ExtensionDataId = PASSTHROUGH_ID_INVALID;

		//-----------------------------------------------------------------------------------------
		// Node Interface
		//-----------------------------------------------------------------------------------------
		virtual const FNodeType* GetType() const override { return GetStaticType(); }
		static const FNodeType* GetStaticType() { return &StaticType; }
	
	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeExtensionDataConstant() = default;

	private:

		static UE_API FNodeType StaticType;

	};


}

#undef UE_API
