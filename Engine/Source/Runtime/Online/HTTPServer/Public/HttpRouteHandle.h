// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once
#include "CoreMinimal.h"
#include "HttpServerRequest.h"

/** Per-route behavior a handler opts into at `BindRoute`. */
struct FHttpRouteOptions final
{
	/** Opt in for prompt ConnectionLiveness expiry while awaiting a response; half-closing clients lose their awaiting response too. */
	bool bDetectClientDisconnect = false;
};

struct FHttpRouteHandleInternal
{
	FHttpRouteHandleInternal(FString InPath, EHttpServerRequestVerbs InVerbs, FHttpRequestHandler InHandler, FHttpRouteOptions InOptions = FHttpRouteOptions())
		: Path(MoveTemp(InPath))
		, Verbs(InVerbs)
		, Handler(MoveTemp(InHandler))
		, Options(MoveTemp(InOptions))
	{ };

	/** The respective bound http path */
	const FString Path;
	/** The qualifying http verbs for which this route is valid */
	const EHttpServerRequestVerbs Verbs;
	/** The respective handler to be invoked */
	const FHttpRequestHandler Handler;
	/** The per-route behavior the binder opted into */
	const FHttpRouteOptions Options;
};

/**
 * FHttpRouteHandle 
 *  Returned by IHttpRouter BindRoute() invocations. 
 *  Clients may test this value to validate and relinquish http router bindings
*/
typedef TSharedPtr<const FHttpRouteHandleInternal> FHttpRouteHandle;
