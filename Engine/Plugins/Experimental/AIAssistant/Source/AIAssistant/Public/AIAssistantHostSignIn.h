// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Delegates/Delegate.h"

namespace UE::AIAssistant
{
	/**
	 * Sign-in owned by the application hosting the assistant, for a host that signs the user in
	 * to their Epic account itself (UEFN, for example). The assistant reports it to its frontend
	 * and routes the frontend's sign-in requests to it, instead of the frontend running a sign-in
	 * of its own.
	 *
	 * Game thread only.
	 */
	class IHostSignIn
	{
	public:
		virtual ~IHostSignIn() = default;

		// Whether the host has a sign-in of its own now. Until it does, the frontend runs its own
		// sign-in and the other members are not used. Once it does, it should keep it: if it
		// stops, the frontend is not told, keeps the last state until the page reloads, and its
		// sign-in requests are ignored.
		virtual bool HasSignIn() const = 0;

		virtual bool IsSignedIn() const = 0;

		// Whether StartSignIn() can start a sign-in now. False while signed in or signing in.
		virtual bool CanSignIn() const = 0;

		// Start the host's sign-in. Returns whether it started. If it did, OnChanged() is
		// broadcast, possibly before this returns.
		virtual bool StartSignIn() = 0;

		// Broadcast each time any of the above may have changed.
		virtual FSimpleMulticastDelegate& OnChanged() = 0;
	};
}
