// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

export enum LogLevel {
    Info = "Info",
    Error = "Error",
    Warning = "Warning",
}

export type SimpleReport = {
    Description: string;
    HasSucceeded: boolean;
    Status: string;
    ReportCreatedOn: string;
    TotalDurationSeconds: number;
    URLLink: string;
    Logs: string[];
    Errors: string[];
    Warnings: string[];
}

export type HistoryItem = {
    TestdataId: string;
    Url: string;
    Change: number;
    HasSucceeded: boolean;
    Date: string;
    TotalDurationSeconds: number;
    ErrorCount: number;
}