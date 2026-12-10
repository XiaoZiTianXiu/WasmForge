// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Asio.h"

////////////////////////////////////////////////////////////////////////////////
class FAsioTcpServer
{
public:
							FAsioTcpServer(asio::io_context& IoContext);
	virtual					~FAsioTcpServer();
	asio::io_context&		GetIoContext();
	bool					IsOpen() const;
	void					Close();
	virtual bool			OnAccept(asio::ip::tcp::socket& Socket) = 0;
	uint32					GetPort() const;
	bool					StartServer(uint32 Port=0, uint32 Backlog=1);
	bool					StopServer();

private:
	void					AsyncAccept();
	asio::ip::tcp::acceptor	Acceptor;
};

/* vim: set noexpandtab : */
