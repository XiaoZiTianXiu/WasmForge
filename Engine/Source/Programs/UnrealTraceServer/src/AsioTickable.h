// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Asio.h"

////////////////////////////////////////////////////////////////////////////////
class FAsioTickable
{
public:
						FAsioTickable(asio::io_context& IoContext);
	virtual				~FAsioTickable();
	asio::io_context&	GetIoContext();
	bool				IsActive() const;
	bool				StartTick(uint32 MillisecondRate);
	bool				StopTick();
	bool				TickOnce(uint32 MillisecondRate);
	virtual void		OnTick() = 0;

private:
	void				AsyncTick();
	asio::steady_timer	Timer;
	uint32				MillisecondRate = 0;
};

/* vim: set noexpandtab : */
