// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.
// The Wasm target devices: "Local Browser" (this computer's default browser, the default device) and
// each browser found installed (Chrome, Edge, Firefox). The editor's Launch On and the Project Launcher pick one; UAT's
// BuildCookRun -run then serves the stage with the engine's web server (Build/Tools/web/serve.py) and opens the page in that
// browser, a named one with its own profile under <Project>/Saved/Wasm/BrowserProfile (WasmPlatform.Automation.cs
// RunClient, OpenBrowser). A device is always connected and has no processes of its own to list or stop.

#pragma once

#include "CoreMinimal.h"
#include "HAL/PlatformMisc.h"
#include "Misc/Paths.h"
#include "Interfaces/ITargetDevice.h"
#include "Interfaces/ITargetPlatformControls.h"

class FWasmLocalBrowserDevice : public ITargetDevice
{
public:
	/** InDeviceName: LocalBrowser, Chrome, Edge or Firefox (UAT's -device=Wasm@<name>) */
	FWasmLocalBrowserDevice(const ITargetPlatformControls& InControls, const FString& InDeviceName, const FString& InDisplayName)
		: Controls(InControls)
		, Name(InDeviceName)
		, DisplayName(InDisplayName)
	{
	}

	static const TCHAR* DefaultDeviceName() { return TEXT("LocalBrowser"); }

	/** The browsers offered by name, looked for where UAT's OpenBrowser looks (Windows, Mac, Linux); empty when not installed */
	static FString FindBrowser(const FString& BrowserName)
	{
#if PLATFORM_MAC
		struct FKnown { const TCHAR* Name; const TCHAR* Bundle; const TCHAR* Exe; };
		static const FKnown Known[] =
		{
			{ TEXT("Chrome"), TEXT("Google Chrome.app"), TEXT("Google Chrome") },
			{ TEXT("Edge"), TEXT("Microsoft Edge.app"), TEXT("Microsoft Edge") },
			{ TEXT("Firefox"), TEXT("Firefox.app"), TEXT("firefox") },
		};
		for (const FKnown& Browser : Known)
		{
			if (BrowserName != Browser.Name)
			{
				continue;
			}
			// The system Applications folder, then the user's
			for (const FString& Applications : { FString(TEXT("/Applications")), FPaths::Combine(FPlatformMisc::GetEnvironmentVariable(TEXT("HOME")), TEXT("Applications")) })
			{
				const FString Exe = FPaths::Combine(Applications, Browser.Bundle, TEXT("Contents/MacOS"), Browser.Exe);
				if (FPaths::FileExists(Exe))
				{
					return Exe;
				}
			}
		}
#elif PLATFORM_LINUX
		struct FKnown { const TCHAR* Name; const TCHAR* Exe; const TCHAR* Folders[3]; };
		static const FKnown Known[] =
		{
			{ TEXT("Chrome"), TEXT("google-chrome"), { TEXT("/usr/bin"), TEXT("/usr/local/bin"), TEXT("/opt/google/chrome") } },
			{ TEXT("Edge"), TEXT("microsoft-edge"), { TEXT("/usr/bin"), TEXT("/usr/local/bin"), TEXT("/opt/microsoft/msedge") } },
			{ TEXT("Firefox"), TEXT("firefox"), { TEXT("/usr/bin"), TEXT("/usr/local/bin"), TEXT("/snap/bin") } },
			{ TEXT("Chromium"), TEXT("chromium"), { TEXT("/usr/bin"), TEXT("/usr/local/bin"), TEXT("/snap/bin") } },
		};
		for (const FKnown& Browser : Known)
		{
			if (BrowserName != Browser.Name)
			{
				continue;
			}
			for (const TCHAR* Folder : Browser.Folders)
			{
				const FString Exe = FPaths::Combine(Folder, Browser.Exe);
				if (FPaths::FileExists(Exe))
				{
					return Exe;
				}
			}
		}
#elif PLATFORM_WINDOWS
		struct FKnown { const TCHAR* Name; const TCHAR* Exe; const TCHAR* Folders[3]; };
		static const FKnown Known[] =
		{
			{ TEXT("Chrome"), TEXT("chrome.exe"), { TEXT("ProgramFiles|Google/Chrome/Application"), TEXT("ProgramFiles(x86)|Google/Chrome/Application"), TEXT("LOCALAPPDATA|Google/Chrome/Application") } },
			{ TEXT("Edge"), TEXT("msedge.exe"), { TEXT("ProgramFiles(x86)|Microsoft/Edge/Application"), TEXT("ProgramFiles|Microsoft/Edge/Application"), nullptr } },
			{ TEXT("Firefox"), TEXT("firefox.exe"), { TEXT("ProgramFiles|Mozilla Firefox"), TEXT("ProgramFiles(x86)|Mozilla Firefox"), nullptr } },
		};
		for (const FKnown& Browser : Known)
		{
			if (BrowserName != Browser.Name)
			{
				continue;
			}
			for (const TCHAR* Folder : Browser.Folders)
			{
				FString Var, Rest;
				if (Folder && FString(Folder).Split(TEXT("|"), &Var, &Rest))
				{
					const FString Base = FPlatformMisc::GetEnvironmentVariable(*Var);
					const FString Exe = FPaths::Combine(Base, Rest, Browser.Exe);
					if (!Base.IsEmpty() && FPaths::FileExists(Exe))
					{
						return Exe;
					}
				}
			}
		}
#endif
		return FString();
	}

	virtual bool Connect() override { return true; }
	virtual void Disconnect() override {}
	virtual ETargetDeviceTypes GetDeviceType() const override { return ETargetDeviceTypes::Browser; }
	virtual FTargetDeviceId GetId() const override { return FTargetDeviceId(Controls.PlatformName(), Name); }
	virtual FString GetName() const override { return DisplayName; }
	virtual FString GetOperatingSystemName() override { return TEXT("Web browser (this computer)"); }
	virtual int32 GetProcessSnapshot(TArray<FTargetDeviceProcessInfo>& OutProcessInfos) override { return 0; }
	virtual const ITargetPlatformControls& GetPlatformControls() const override { return Controls; }
	virtual bool IsConnected() override { return true; }
	// True for every browser: IsDefault marks the default device of its own device service, and TargetDeviceServices starts
	// (so answers proxy pings for) only those; with false, the editor never had a proxy for the named browsers, and Launch On
	// passed UAT no -device= for them. The platform's default device is GetDefaultDevice (Local Browser)
	virtual bool IsDefault() const override { return true; }
	virtual bool PowerOff(bool Force) override { return false; }
	virtual bool PowerOn() override { return true; }
	virtual bool Reboot(bool bReconnect = false) override { return false; }
	virtual bool SupportsFeature(ETargetDeviceFeatures Feature) const override { return false; }
	virtual bool TerminateProcess(const int64 ProcessId) override { return false; }
	virtual void SetUserCredentials(const FString& UserName, const FString& UserPassword) override {}
	virtual bool GetUserCredentials(FString& OutUserName, FString& OutUserPassword) override { return false; }

private:
	const ITargetPlatformControls& Controls;
	FString Name;
	FString DisplayName;
};
