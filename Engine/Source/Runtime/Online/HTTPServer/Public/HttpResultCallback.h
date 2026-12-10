// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
#pragma once

#include "CoreMinimal.h"
#include "HttpServerResponse.h"

/**
* FHttpResultCallback
* This callback is intended to be invoked exclusively by FHttpRequestHandler delegates.
*
* Reentry contract: the callback may be invoked again, on the same call stack or on a later tick, after a streaming response with `MultipleWriteStream | HasAdditionalWrites` or after an informational (1xx) response other than 101.
* The connection queues each response that arrives while an earlier response is still being written, in order, and writes it once the earlier responses finish. The queue has no limit, so a producer that outruns a slow reader grows memory until the connection completes or closes.
* A response is dropped when the request no longer expects one, when the connection is destroyed, or when an informational response targets a client whose version is not HTTP/1.1.
* A `SkipHeaderWrite` continuation is dropped unless an earlier accepted response of the same request left a stream open, and a response that writes headers closes the connection while such a stream is open.
*
* @param Response The response to write
*/
typedef TFunction<void(TUniquePtr<FHttpServerResponse>&& Response)> FHttpResultCallback;


