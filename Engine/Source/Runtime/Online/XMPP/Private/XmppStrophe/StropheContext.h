// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_XMPP_STROPHE

typedef struct _xmpp_ctx_t xmpp_ctx_t;

class FStropheContext
{
public:
	explicit FStropheContext();
	~FStropheContext();

	// Do not allow copies/assigns
	FStropheContext(const FStropheContext& Other) = delete;
	FStropheContext(FStropheContext&& Other) = delete;
	FStropheContext& operator=(const FStropheContext& Other) = delete;
	FStropheContext& operator=(FStropheContext&& Other) = delete;

	xmpp_ctx_t* GetContextPtr() const { return XmppContextPtr; }

private:
	xmpp_ctx_t* XmppContextPtr;
};

#endif
