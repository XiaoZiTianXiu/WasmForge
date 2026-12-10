// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import React from 'react';
import { useNavigate, useParams } from 'react-router-dom';
import backend from '../backend';

export const DebugView: React.FC = () => {

    const navigate = useNavigate();
    const params = useParams<{ leaseId?: string }>();

    if (params.leaseId) {

        const getLease = async () => {
            try {
                const lease = await backend.getLease(params.leaseId!);

                if (lease) {

                  navigate(`/log/${lease.logId}`, {replace: true});

                } else {
                    console.error("Unable to get lease ", params.leaseId);
                }

            } catch (error) {
                console.error(error);
            }
        }

        getLease();
    }

    return null;

}