// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/UnrealString.h"

/**
 * Builders for the XML metadata frames sent to an NDI sender.
 *
 * Kept separate from FNDIStreamReceiver so the formatting can be exercised without a loaded runtime
 * library, a receiver instance or a connected sender.
 */
namespace UE::NDIMedia::Metadata
{
	/**
	 * Replaces the five characters that cannot appear literally in XML character data or inside a
	 * quoted attribute value with their predefined entities.
	 */
	FString EscapeText(const FString& InText);

	/**
	 * Builds <Element>ElementData</Element>.
	 *
	 * InElementData is escaped. InElement is used verbatim: an element name that is not a valid XML
	 * name cannot be rescued by escaping, so supplying one is a caller error.
	 */
	FString BuildElement(const FString& InElement, const FString& InElementData);

	/**
	 * Builds <Element Key0="Value0" Key1="Value1" Keyn="Valuen"/>.
	 *
	 * Attribute values are escaped. InElement and the attribute keys are used verbatim, for the
	 * reason given above. Each key appears exactly once, as required by the XML "Unique Att Spec"
	 * well-formedness constraint.
	 */
	FString BuildElement(const FString& InElement, const TMap<FString, FString>& InAttributes);
}
