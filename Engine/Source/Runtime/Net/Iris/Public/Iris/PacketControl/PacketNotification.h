// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"

namespace UE::Net
{

/** Enum used to report packet notifications to DataStreams. */
enum class EPacketDeliveryStatus : uint8
{
	/** The packet was delivered. */
	Delivered,
	/** The packet was lost or ignored by the recipient due to out of order delivery for example. */
	Lost,
	/** Free any resource related to this packet, such as a DataStreamRecord. Typically used when closing connections and similar scenarios. */
	Discard,
};

}
