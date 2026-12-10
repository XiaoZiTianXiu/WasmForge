// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Blueprint/ScriptExceptionCapture.h"
#include "Containers/UnrealString.h"
#include "Logging/LogVerbosity.h"
#include "Misc/CoreMisc.h"
#include "Templates/Function.h"
#include "Templates/UnrealTemplate.h"

namespace UE::ToolsetRegistry
{
	/// Register for tracking of tool call exceptions for the lifetime of this object.
	///
	/// This is FScopedScriptExceptionCapture under the names used by tool call code, plus the
	/// script messages the tool call forwards to HandleScriptMessage. Code that doesn't otherwise
	/// depend on the toolset registry (e.g. tests of a subsystem) can use
	/// FScopedScriptExceptionCapture directly.
	class FToolCallExceptionHandler : public FScopedScriptExceptionCapture
	{
	public:
		/// Description of script exceptions raised by UKismetSystemLibrary::RaiseScriptError or
		/// FBlueprintCoreDelegates::ThrowScriptException via
		/// FBlueprintCoreDelegates::OnScriptException during the lifetime of this object, then the
		/// Error script messages given to HandleScriptMessage. Empty if none.
		FString GetException() const
		{
			FString Exception = GetCapturedMessage();
			if (!ScriptMessageErrors.IsEmpty())
			{
				if (!Exception.IsEmpty())
				{
					Exception += TEXT("\n");
				}
				Exception += ScriptMessageErrors;
			}
			return Exception;
		}

		/// Reports an Error from the FScriptExceptionHandler channel as a tool error, and logs any other
		/// verbosity as the default handler would. Native code with no script frame reports there, never on OnScriptException.
		void HandleScriptMessage(ELogVerbosity::Type Verbosity, const TCHAR* Message, const TCHAR* StackMessage)
		{
			if (Verbosity != ELogVerbosity::Error)
			{
				FScriptExceptionHandler::LoggingExceptionHandler(Verbosity, Message, StackMessage);
				return;
			}

			// Captured then logged at Log rather than Error: the tool result is this error's report.
			FScriptExceptionHandler::LoggingExceptionHandler(ELogVerbosity::Log, Message, StackMessage);
			if (!ScriptMessageErrors.IsEmpty())
			{
				ScriptMessageErrors += TEXT("\n");
			}
			ScriptMessageErrors += Message;
		}

		/// Call a function within a scope where it's possible to call
		/// UKismetSystemLibrary::RaiseScriptError() without dynamically calling a UFunction.
		///
		/// When tools are executed via FBlueprintLibraryToolset, a stack frame is configured and
		/// the appropriate method of a class derived from UToolsetDefinition is called.
		/// In test cases it is convenient to be able to call a toolset method directly from C++
		/// but this does not result in the configuration of a Blueprints stack frame (FFrame)
		/// which results in UKismetSystemLibrary::RaiseScriptError() silently doing nothing.
		///
		/// This method calls the specified function within a scope that has a stack frame
		/// constructed on the calling thread such that calls to
		/// UKismetSystemLibrary::RaiseScriptError() within Func will notify this class of the
		/// errors.
		///
		/// @warning This is intended to be only used for testing tools derived from
		/// UToolsetDefinition.
		///
		/// @param Func Function to call within a test scope.
		///
		void CaptureErrorsIn(TFunction<void()>&& Func)
		{
			CallWithinScriptContext(MoveTemp(Func));
		}

	private:
		FString ScriptMessageErrors;
	};
}
