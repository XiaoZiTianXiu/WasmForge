// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "GDTF/DMXGDTFNode.h"

namespace UE::DMX::GDTF
{
	class FDMXGDTFLaserGeometry;

	/** This XML node specifies the protocol for a Laser (XML node <Protocol>) */
	class DMXGDTF_API FDMXGDTFLaserProtocol
		: public FDMXGDTFNode
	{
	public:
		FDMXGDTFLaserProtocol(const TSharedRef<FDMXGDTFLaserGeometry>& InLaserGeometry);

		//~ Begin DMXGDTFGeneralGeometryNode interface
		virtual const TCHAR* GetXmlTag() const override { return TEXT("Protocol"); }
		virtual void Initialize(const FXmlNode& XmlNode) override;
		virtual FXmlNode* CreateXmlNode(FXmlNode& Parent) override;
		//~ End DMXGDTFGeneralGeometryNode interface

		/** Name of the protocol */
		FString Name;

		/** The outer laser geometry */
		const TWeakPtr<FDMXGDTFLaserGeometry> OuterLaserGeometry;
	};
}
