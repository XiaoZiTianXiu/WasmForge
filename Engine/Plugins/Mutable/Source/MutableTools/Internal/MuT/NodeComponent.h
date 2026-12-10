// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuT/Node.h"
#include "MuT/NodeLOD.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{
	class NodeSkeletalMeshNew;

	class NodeComponent : public Node
	{
	public:
        // Node interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

        //-----------------------------------------------------------------------------------------
        // Own interface
        //-----------------------------------------------------------------------------------------

		virtual const class NodeComponentNew* GetParentComponentNew() const = 0;

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		inline ~NodeComponent() = default;

	private:

		static UE_API FNodeType StaticType;

	};


}

#undef UE_API
