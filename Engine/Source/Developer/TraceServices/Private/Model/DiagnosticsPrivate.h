// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "TraceServices/Model/Diagnostics.h"

namespace TraceServices
{

class FDiagnosticsProvider : public IDiagnosticsProvider
{
public:
	explicit FDiagnosticsProvider(IAnalysisSession& Session);
	virtual ~FDiagnosticsProvider() = default;

	virtual bool IsSessionInfoAvailable() const override;
	virtual const FSessionInfo& GetSessionInfo() const override;
	void SetSessionInfo(const FSessionInfo& InSessionInfo);

private:
	IAnalysisSession& Session;
	FSessionInfo SessionInfo;
	bool bIsSessionInfoAvailable = false;
};

} // namespace TraceServices
