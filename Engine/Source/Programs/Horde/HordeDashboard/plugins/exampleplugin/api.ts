// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import backend from "horde/backend";

export async function getGreeting(): Promise<string> {
    return new Promise<string>((resolve, reject) => {
        backend.fetch.get(`/api/v1/exampleplugin/greeting`).then((response) => {
            resolve(response.data as string);
        }).catch(reason => { reject(reason); });
    });
}