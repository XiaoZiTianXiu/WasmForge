// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"
#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuT/Node.h"
#include "MuT/NodeImageObject.h"
#include "MuT/NodeMaterialObject.h"
#include "MuT/NodeSkeletalMeshObject.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{

	/** Base class of any node that outputs a Bool value. */
	class NodeBool : public Node
	{
	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		inline ~NodeBool() = default;

	private:

		static UE_API FNodeType StaticType;

	};


	/** Node returning a Bool constant value. */
	class NodeBoolConstant : public NodeBool
	{
	public:

		bool Value = false;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeBoolConstant() = default;

	private:

		static UE_API FNodeType StaticType;

	};


	/** Node that defines a Bool model parameter. */
	class NodeBoolParameter : public NodeBool
	{
	public:

		bool DefaultValue;
		FString Name;
		FString UID;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeBoolParameter() = default;

	private:

		static UE_API FNodeType StaticType;

	};


	/** Node that returns the oposite of the input value. */
	class NodeBoolNot : public NodeBool
	{
	public:

		Ptr<NodeBool> Source;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeBoolNot() = default;

	private:

		static UE_API FNodeType StaticType;

	};


	/** */
	class NodeBoolAnd : public NodeBool
	{
	public:

		Ptr<NodeBool> A;
		Ptr<NodeBool> B;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeBoolAnd() = default;

	private:

		static UE_API FNodeType StaticType;

	};


	/** */
	class NodeBoolOr : public NodeBool
	{
	public:
		Ptr<NodeBool> A;
		Ptr<NodeBool> B;
		
	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeBoolOr() = default;

	private:

		static UE_API FNodeType StaticType;

	};


	/** Node returning whether a Skeletal Mesh object is null. */
	class NodeBoolIsSkeletalMeshObjectNull : public NodeBool
	{
	public:

		/** Object checked for null. */
		Ptr<NodeSkeletalMeshObject> Object;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeBoolIsSkeletalMeshObjectNull() = default;

	private:

		static UE_API FNodeType StaticType;

	};


	/** Node returning whether a Texture object is null. */
	class NodeBoolIsImageObjectNull : public NodeBool
	{
	public:

		/** Object checked for null. */
		Ptr<NodeImageObject> Object;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeBoolIsImageObjectNull() = default;

	private:

		static UE_API FNodeType StaticType;

	};


	/** Node returning whether a Material object is null. */
	class NodeBoolIsMaterialObjectNull : public NodeBool
	{
	public:

		/** Object checked for null. */
		Ptr<NodeMaterialObject> Object;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeBoolIsMaterialObjectNull() = default;

	private:

		static UE_API FNodeType StaticType;

	};
}

#undef UE_API
