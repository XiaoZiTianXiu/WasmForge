// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

import { Stack, Text } from "@fluentui/react";
import { Component, ErrorInfo, ReactNode } from "react";
import { errorDialogStore } from "./ErrorStore";

interface Props {
   children?: ReactNode;
}

interface State {
   hasError: boolean;
}

class ErrorBoundary extends Component<Props, State> {
   public state: State = {
      hasError: false
   };

   public static getDerivedStateFromError(_: Error): State {
      return { hasError: true };
   }

   public componentDidCatch(error: Error, errorInfo: ErrorInfo) {      
      console.error("Uncaught Exception:", error, errorInfo);
      errorDialogStore.set({
         reason: `${error}`,
         title: `Uncaught Exception`,
         message: `Error: ${error}\n\n${errorInfo?.componentStack}`

      }, true);
   }

   public render() {

      if (this.state.hasError) {
         return <Stack style={{padding: 128}}><Text variant="mediumPlus">Uncaught Exception, please see console for more information</Text></Stack>;
      }
                  
      return this.props.children;
   }

   static error?: Error;
   static errorInfo?: ErrorInfo;
}

export default ErrorBoundary;