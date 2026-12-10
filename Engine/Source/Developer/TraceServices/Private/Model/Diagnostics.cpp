// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "TraceServices/Model/Diagnostics.h"
#include "Model/DiagnosticsPrivate.h"
#include "UObject/NameTypes.h"

namespace TraceServices
{

FDiagnosticsProvider::FDiagnosticsProvider(IAnalysisSession& InSession)
	: Session(InSession)
{
}

void FDiagnosticsProvider::SetSessionInfo(const FSessionInfo& InSessionInfo)
{
	Session.WriteAccessCheck();
	SessionInfo = InSessionInfo;
	bIsSessionInfoAvailable = true;
}

bool FDiagnosticsProvider::IsSessionInfoAvailable() const
{
	Session.ReadAccessCheck();
	return bIsSessionInfoAvailable;
}

const FSessionInfo& FDiagnosticsProvider::GetSessionInfo() const
{
	Session.ReadAccessCheck();
	return SessionInfo;
}

FName GetDiagnosticsProviderName()
{
	static const FName Name("DiagnosticsProvider");
	return Name;
}

const IDiagnosticsProvider* ReadDiagnosticsProvider(const IAnalysisSession& Session)
{
	return Session.ReadProvider<IDiagnosticsProvider>(GetDiagnosticsProviderName());
}

} // namespace TraceServices
