// config awal
export function createDefaultAquariumConfig() {
    return {
        hardwareInfo: {
            microcontroller: null,
            tempSensor: null,
            lighting: null,
            feeder: null,
            firmwareVersion: null,
        },
        tempConfig: {
            unit: "Celsius",
            targetTemp: 29,
            minTempThreshold: 28,
            maxTempThreshold: 30,
            mode: "MANUAL",
            manualControlState: "OFF",
        },
        lightingConfig: {
            mode: "MANUAL",
            manualControlState: "OFF",
            schedule: {
                startTime: null,
                endTime: null,
                durationHours: null,
                isActive: false,
            },
        },
        feederConfig: {
            mode: "MANUAL",
            schedules: [],
        },
        systemConfig: {
            pollFrequency: 30,
            timezone: "Asia/Jakarta",
        },
    };
}
