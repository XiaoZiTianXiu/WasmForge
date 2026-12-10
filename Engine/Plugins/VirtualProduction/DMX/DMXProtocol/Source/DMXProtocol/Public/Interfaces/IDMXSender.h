// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "DMXProtocolCommon.h"

#include "Templates/SharedPointer.h"

class FDMXSignal;

/** */
class DMXPROTOCOL_API IDMXSender
	: public TSharedFromThis<IDMXSender>
{
public:
	virtual ~IDMXSender()
	{}

	/** Sends the DMX signal. Note, this may called concurrently from various threads */
	virtual void SendDMXSignal(const FDMXSignalSharedRef& DMXSignal) = 0;

	/** DEPRECATED 5.0 */
	UE_DEPRECATED(5.0, "Deprecated without replacement. Classes that implement IDMXSender do no longer need to implement this method.")
	virtual void ClearBuffer() {};
};
