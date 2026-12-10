// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

namespace UnrealToolbox
{
	static class ToolboxTelemetrySchema
	{
		public const int SchemaVersion = 1;
	}

	static class ToolboxTelemetryEventNames
	{
		public const string AppProcessStarted = "Toolbox.AppProcessStarted";
		public const string AppStartupCompleted = "Toolbox.AppStartupCompleted";
		public const string AppClosed = "Toolbox.AppClosed";
		public const string CatalogRefreshCompleted = "Toolbox.CatalogRefreshCompleted";
		public const string ToolInstallCompleted = "Toolbox.ToolInstallCompleted";
		public const string ToolUpdateCompleted = "Toolbox.ToolUpdateCompleted";
		public const string ToolLaunchHandoffCompleted = "Toolbox.ToolLaunchHandoffCompleted";
		public const string ToolExtensionActionCompleted = "Toolbox.ToolExtensionActionCompleted";
		public const string SelfUpdateStageCompleted = "Toolbox.SelfUpdateStageCompleted";
		public const string DiagnosticsBundleCreated = "Toolbox.DiagnosticsBundleCreated";
	}

	enum ToolboxTelemetryAuthState
	{
		SignedIn,
		MissingToken,
		Expired,
		Unknown,
	}

	enum ToolboxTelemetryErrorKind
	{
		None,
		Network,
		Auth,
		Permission,
		ElevationRequired,
		MsiBusy,
		MsiFailed,
		ProcessFailed,
		InvalidManifest,
		UnsupportedPlatform,
		MissingFile,
		Timeout,
		Cancelled,
		Unknown,
	}

	enum ToolboxTelemetryInstallKind
	{
		Msi,
		Command,
		DownloadOnly,
		Local,
		Unknown,
	}

	enum ToolboxTelemetryLaunchKind
	{
		Command,
		Executable,
		Url,
		Manual,
	}

	enum ToolboxTelemetryExtensionKind
	{
		StatusProvider,
		UrlHandler,
		SettingsPage,
		ContextMenu,
		BackgroundService,
		Unknown,
	}

	enum ToolboxTelemetryExtensionHostKind
	{
		InProcess,
		OutOfProcess,
		External,
		Unknown,
	}

	enum ToolboxTelemetryExtensionAction
	{
		Refresh,
		HandleUrl,
		Unknown,
	}

	enum ToolboxTelemetrySelfUpdateStage
	{
		Check,
		Download,
		Relaunch,
	}

	enum ToolboxTelemetrySourceKind
	{
		Horde,
		GitHub,
		UnrealGameSync,
		Local,
		Future,
		Unknown,
	}

	enum ToolboxTelemetryStartupCatalogState
	{
		Success,
		Failed,
		Skipped,
		Offline,
	}
}
