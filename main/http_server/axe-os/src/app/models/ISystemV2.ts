export interface ISystemV2Network {
    hostname: string;
    ssid: string;
    macAddr: string;
    ipAddr: string;
    wifiStatus: string;
    wifiRSSI: number;
}

export interface ISystemV2Memory {
    freeHeap: number;
    freeHeapInt: number;
}

export interface ISystemV2 {
    deviceModel: string;
    displayName?: string; // OSM: name of the product, e.g. "Open Nexus S1" for deviceModel "Nexus S1-1"
    asicModel: string;
    version: string;
    uptimeSeconds: number;
    lastResetReason: string;
    network: ISystemV2Network;
    memory: ISystemV2Memory;
}
