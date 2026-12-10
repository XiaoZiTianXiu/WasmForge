// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuT/Node.h"
#include "MuT/NodeComponent.h"
#include "MuT/NodeBool.h"

#define UE_API MUTABLETOOLS_API

namespace UE::Mutable::Private
{

	/** This node selects an output Component between two options based on a boolean condition. */
	class NodeComponentConditional : public NodeComponent
	{
	public:

		Ptr<NodeBool> Condition;

		Ptr<NodeComponent> True;

		Ptr<NodeComponent> False;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

		// NodeComponent interface
		virtual const class NodeComponentNew* GetParentComponentNew() const override { check(false); return nullptr; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeComponentConditional() = default;

	private:

		static UE_API FNodeType StaticType;

	};

}

#undef UE_API
