// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "HttpServerModule.h"
#include "CoreGlobals.h"
#include "HttpListener.h"
#include "Modules/ModuleManager.h"
#include "Stats/Stats.h"

class FHttpServerModuleImpl
{
public:
	/** The association of port bindings and respective HTTP listeners. Shared rather than unique so a tick can hold a listener alive while a handler replaces it. */
	TMap<uint32, TSharedPtr<FHttpListener>> Listeners;

	/** Whether GetHttpRouter automatically starts listeners */
	bool bHttpListenersEnabled = false;
};

DEFINE_LOG_CATEGORY(LogHttpServerModule);

// FHttpServerModule 
IMPLEMENT_MODULE(FHttpServerModule, HTTPServer);

FHttpServerModule* FHttpServerModule::Singleton = nullptr;

FHttpServerModule::FHttpServerModule()
	: Impl(new FHttpServerModuleImpl)
{
}

FHttpServerModule::~FHttpServerModule()
{
	delete Impl;
	Impl = nullptr;
}

void FHttpServerModule::StartupModule()
{
	Singleton = this;
}

void FHttpServerModule::ShutdownModule()
{
	// stop all listeners
	StopAllListeners();

	// destroy all listeners
	Impl->Listeners.Empty();

	Singleton = nullptr;
}

void FHttpServerModule::StartAllListeners()
{
	Impl->bHttpListenersEnabled = true;

	UE_LOGF(LogHttpServerModule, Log,
		"Starting all listeners...");

	for (const auto& Listener : Impl->Listeners)
	{
		if (!Listener.Value->IsListening())
		{
			Listener.Value->StartListening();
		}
	}
	UE_LOGF(LogHttpServerModule, Log,
		"All listeners started");
}

void FHttpServerModule::StopAllListeners()
{
	UE_LOGF(LogHttpServerModule, Log,
		"Stopping all listeners...");

	Impl->bHttpListenersEnabled = false;

	for (const auto& Listener : Impl->Listeners)
	{
		if (Listener.Value->IsListening())
		{
			Listener.Value->StopListening();
		}
	}

	UE_LOGF(LogHttpServerModule, Log,
		"All listeners stopped");

}

bool FHttpServerModule::HasPendingListeners() const
{
	for (const auto& Listener : Impl->Listeners)
	{
		if (Listener.Value->HasPendingConnections())
		{
			return true;
		}
	}
	return false;
}

bool FHttpServerModule::IsAvailable()
{
	return nullptr != Singleton;
}

FHttpServerModule& FHttpServerModule::Get()
{
	if (nullptr == Singleton)
	{
		check(IsInGameThread());
		FModuleManager::LoadModuleChecked<FHttpServerModule>("HTTPServer");
	}
	check(Singleton);
	return *Singleton;
}

void FHttpServerModule::SetListenerBindAddress(uint32 Port, const FString& BindAddress)
{
	check(IsInGameThread());
	FHttpServerConfig::SetRuntimeBindAddress(Port, BindAddress); // UE 5.9
}

TSharedPtr<IHttpRouter> FHttpServerModule::GetHttpRouter(uint32 Port, bool bFailOnBindFailure /* = false */)
{
	check(Singleton == this);

	bool bFailedToListen = false;

	// We may already have a listener for this port
	TSharedPtr<FHttpListener>* ExistingListener = Impl->Listeners.Find(Port);
	if (ExistingListener)
	{
		if (Impl->bHttpListenersEnabled)
		{
			if (ExistingListener->Get()->IsListening())
			{
				UE_LOGF(LogHttpServerModule, Verbose, "[%s] found an existing, active listener for port %d", __FUNCTION__, Port);
				return ExistingListener->Get()->GetRouter();
			}
			else
			{
				// Invalid ports must be removed so global startup does not retry them.
				const bool bPreserveRouter = bFailOnBindFailure && Port <= MAX_uint16;
				const TSharedPtr<FHttpListener> Listener = *ExistingListener;
				if (bPreserveRouter && Listener->StartListening())
				{
					return Listener->GetRouter();
				}
				if (bPreserveRouter)
				{
					UE_LOGF(LogHttpServerModule, Error, "[%s] failed to restart the existing listener for port %u", __FUNCTION__, Port);
					return nullptr;
				}
				// get rid of it and create a new one for now
				Impl->Listeners.Remove(Port);
			}
		}
		else
		{
			UE_LOGF(LogHttpServerModule, Verbose, "[%s] found an existing listener for port %d but listeners are currently disabled", __FUNCTION__, Port);
			return ExistingListener->Get()->GetRouter();
		}
	}

	// Otherwise create a new one
	UE_LOGF(LogHttpServerModule, VeryVerbose, "[%s] creating a new listener for port %d", __FUNCTION__, Port);
	TSharedPtr<FHttpListener> NewListener = MakeShared<FHttpListener>(Port);

	// Try to start this listener now
	if (Impl->bHttpListenersEnabled)
	{
		if (!NewListener->StartListening())
		{
			UE_LOGF(LogHttpServerModule, Warning, "[%s] failed to start listening on port %d! (bFailOnBindFailure? %ls)", __FUNCTION__, Port, *LexToString(bFailOnBindFailure));
			bFailedToListen = true;
		}
	}

	if (bFailedToListen && bFailOnBindFailure)
	{
		// if we actually failed to listen on a port for whatever reason
		// (i.e. listeners are enabled and we attempted to do so) then
		// let the one we created fall out of scope and try again next time
		return nullptr;
	}
	else
	{
		// the legacy behavior returns the router regardless of listener success
		const auto& NewListenerRef = Impl->Listeners.Add(Port, MoveTemp(NewListener));
		return NewListenerRef->GetRouter();
	}
}

TSharedPtr<IHttpRouter> FHttpServerModule::StartListener(uint32 Port)
{
	check(IsInGameThread());
	check(Singleton == this);
	if (Port == 0 || Port > MAX_uint16)
	{
		UE_LOGF(LogHttpServerModule, Error, "Invalid HTTP listener port %u", Port);
		return nullptr;
	}
	TSharedPtr<FHttpListener>& RegisteredListener = Impl->Listeners.FindOrAdd(Port);
	if (!RegisteredListener)
	{
		RegisteredListener = MakeShared<FHttpListener>(Port);
	}
	const TSharedPtr<FHttpListener> Listener = RegisteredListener;
	if (!Listener->IsListening() && !Listener->StartListening())
	{
		return nullptr;
	}
	return Listener->GetRouter();
}

void FHttpServerModule::StopListener(uint32 Port)
{
	check(IsInGameThread());
	check(Singleton == this);
	if (const TSharedPtr<FHttpListener>* Listener = Impl->Listeners.Find(Port))
	{
		(*Listener)->StopListening(false);
	}
}

bool FHttpServerModule::IsListening(uint32 Port, const TSharedPtr<IHttpRouter>& Router) const
{
	check(IsInGameThread());
	check(Singleton == this);
	const TSharedPtr<FHttpListener>* Listener = Impl->Listeners.Find(Port);
	return Router.IsValid() && Listener && (*Listener)->IsListening() && (*Listener)->GetRouter() == Router;
}

bool FHttpServerModule::Tick(float DeltaTime)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_FHttpServerModule_Tick);
	check(Singleton == this);

	// Snapshotted because a handler runs inside this walk and can bind a fresh port, which rehashes the map, or replace an existing binding, which would free the listener being ticked.
	TArray<TSharedPtr<FHttpListener>, TInlineAllocator<8>> ListenersToTick;
	ListenersToTick.Reserve(Impl->Listeners.Num());
	for (const TPair<uint32, TSharedPtr<FHttpListener>>& Listener : Impl->Listeners)
	{
		ListenersToTick.Add(Listener.Value);
	}

	for (const TSharedPtr<FHttpListener>& Listener : ListenersToTick)
	{
		Listener->Tick(DeltaTime);
	}
	return true;
}

void FHttpServerModule::TickListener(uint32 Port, float DeltaTime)
{
	QUICK_SCOPE_CYCLE_COUNTER(STAT_FHttpServerModule_TickListener);
	check(IsInGameThread());
	check(Singleton == this);

	// Hold a ref - a handler can rebind this port, which would free the listener mid-tick.
	if (const TSharedPtr<FHttpListener>* Listener = Impl->Listeners.Find(Port))
	{
		const TSharedPtr<FHttpListener> ListenerToTick = *Listener;
		ListenerToTick->Tick(DeltaTime);
	}
}
