// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import backend from '.';

export type SiteConfig = {
    environment: "dev" | "production" | "dev-local" | "";
    plugins?: string[];
    datadogClient?: string;
}

export function getSiteConfig(): SiteConfig {

	const serverEnvironment = backend.serverInfo?.environment;
	const isDev = serverEnvironment === "Development";

	return {
		"environment": isDev ? "dev" : "production",
		"datadogClient" : "",
		"plugins": [
			"AutomatedTestSession",
			"UnrealAutomatedTests",
			"SimpleTestReport"
		]
	};
}
