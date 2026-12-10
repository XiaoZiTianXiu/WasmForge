// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "MuR/Image.h"
#include "MuR/Ptr.h"
#include "MuR/RefCounted.h"
#include "MuT/Node.h"
#include "MuT/NodeImage.h"

#define UE_API MUTABLETOOLS_API


namespace UE::Mutable::Private
{

	/** Node that composes a new image by gathering pixel data from channels in other images. */
	class NodeImageFormat : public NodeImage
	{
	public:

		EImageFormat Format = EImageFormat::None;
		EImageFormat FormatIfAlpha = EImageFormat::None;
		bool bNeedsNormalmapLAEncoding = false;

		Ptr<NodeImage> Source;

	public:

		// Node Interface
		virtual const FNodeType* GetType() const override { return &StaticType; }
		static const FNodeType* GetStaticType() { return &StaticType; }

	protected:

		/** Forbidden. Manage with the Ptr<> template. */
		~NodeImageFormat() = default;

	private:

		static UE_API FNodeType StaticType;

	};


}

#undef UE_API
