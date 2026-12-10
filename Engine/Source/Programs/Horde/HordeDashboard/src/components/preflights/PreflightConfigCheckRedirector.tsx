// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import React from 'react';
import { Navigate } from 'react-router-dom';
import { useQuery } from "horde/base/utilities/hooks";
import { errorDialogStore } from '../error/ErrorStore';

function setError(message: string) {

   console.error(message);

   message = `${message}\n\nReferring URL: ${encodeURI(window.location.href)}`

   errorDialogStore.set({

      title: `Error handling Preflight Configuration`,
      message: message

   }, true);

}

// redirect from external source, where horde stream id, etc are not known by that application
export const PreflightConfigRedirector: React.FC = () => {

   const query = useQuery();

   const shelvedCL = !query.get("shelvedchange") ? "" : query.get("shelvedchange")!;
   
   if (!shelvedCL) { 
      setError("No shelved change specified");
   } else {
      return <Navigate to={`/index?preflightconfig=${shelvedCL}`} replace={true} />
   }

   return null;

}