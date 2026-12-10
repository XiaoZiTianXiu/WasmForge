// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { GetTemplateRefResponse, StreamData } from './Api';

class TemplateCache {

	getStreamTemplates(stream: StreamData): Promise<GetTemplateRefResponse[]> {

		// if this seems odd, it is, part of cleanup to solely use GetTemplateRefResponse and effectively ignpre legacy GetTemplateResponse
		return new Promise<GetTemplateRefResponse[]>(resolve => {
			resolve(stream.templates ?? []);
		});
	}

	initialize() {
	}
}

const templateCache = new TemplateCache();
export default templateCache;