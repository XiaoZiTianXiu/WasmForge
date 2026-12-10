// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { datadogLogs, StatusType } from '@datadog/browser-logs';
import { getSiteConfig } from '../backend/Config';

export const initDatadog = () => {

	const siteConfig = getSiteConfig();

	if (!siteConfig.datadogClient) {
		return;
	}	

	datadogLogs.init({
		clientToken: siteConfig.datadogClient,
		//datacenter: Datacenter.US,
		env: siteConfig.environment === "production" ? "prod" : "dev",
		forwardErrorsToLogs: true,
		sampleRate: 100

	});

	datadogLogs.logger.setLevel(StatusType.error);
	datadogLogs.addLoggerGlobalContext('hordedashboard', { env: siteConfig.environment, username: siteConfig.environment === 'dev-local' ? 'local.developer' : ""});	

};

export const setDatadogUser = (username: string) => {

	const siteConfig = getSiteConfig();

	if (!siteConfig.datadogClient) {
		return;
	}	

	datadogLogs.addLoggerGlobalContext('hordedashboard', { username: username, env: siteConfig.environment });
};



