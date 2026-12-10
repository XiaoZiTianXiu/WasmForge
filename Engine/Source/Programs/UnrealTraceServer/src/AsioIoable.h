// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Asio.h"

////////////////////////////////////////////////////////////////////////////////
class FAsioIoSink
{
public:
	virtual void	OnIoComplete(uint32 Id, int32 Size) = 0;
};

////////////////////////////////////////////////////////////////////////////////
class FAsioIoable
{
public:
	virtual			~FAsioIoable() = default;
	virtual bool	IsOpen() const = 0;
	virtual void	Close() = 0;

protected:
	bool			SetSink(FAsioIoSink* Ptr, uint32 Id);
	void			OnIoComplete(const asio::error_code& ErrorCode, int32 Size);

private:
	FAsioIoSink*	SinkPtr = nullptr;
	uint32			SinkId;
};

////////////////////////////////////////////////////////////////////////////////
class FAsioReadable
	: public virtual FAsioIoable
{
public:
	virtual bool	HasDataAvailable() const = 0;
	virtual bool	Read(void* Dest, uint32 Size, FAsioIoSink* Sink, uint32 Id) = 0;
	virtual bool	ReadSome(void* Dest, uint32 DestSize, FAsioIoSink* Sink, uint32 Id) = 0;
};



////////////////////////////////////////////////////////////////////////////////
class FAsioWriteable
	: public virtual FAsioIoable
{
public:
	virtual bool	Write(const void* Src, uint32 Size, FAsioIoSink* Sink, uint32 Id) = 0;
};

/* vim: set noexpandtab : */
