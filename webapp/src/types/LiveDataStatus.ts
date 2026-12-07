export interface ValueObject {
    v: number; // value
    u: string; // unit
    d: number; // digits
    max: number;
}

export interface InverterStatistics {
    name: ValueObject;
    Power?: ValueObject;
    Voltage?: ValueObject;
    Current?: ValueObject;
    'Voltage Ph1-N'?: ValueObject;
    'Current Ph1'?: ValueObject;
    'Power Ph1'?: ValueObject;
    'Voltage Ph2-N'?: ValueObject;
    'Current Ph2'?: ValueObject;
    'Power Ph2'?: ValueObject;
    'Voltage Ph3-N'?: ValueObject;
    'Current Ph3'?: ValueObject;
    'Power Ph3'?: ValueObject;
    'Power DC'?: ValueObject;
    YieldDay?: ValueObject;
    YieldTotal?: ValueObject;
    Frequency?: ValueObject;
    Temperature?: ValueObject;
    PowerFactor?: ValueObject;
    ReactivePower?: ValueObject;
    Efficiency?: ValueObject;
    Irradiation?: ValueObject;
}

export interface RadioStatistics {
    tx_request: number;
    tx_re_request: number;
    rx_success: number;
    rx_fail_nothing: number;
    rx_fail_partial: number;
    rx_fail_corrupt: number;
    rssi: number;
}

export interface Inverter {
    serial: string;
    name: string;
    order: number;
    data_age: number;
    data_age_ms: number;
    poll_enabled: boolean;
    reachable: boolean;
    producing: boolean;
    limit_relative: number;
    limit_absolute: number;
    events: number;
    AC: InverterStatistics[];
    DC: InverterStatistics[];
    INV: InverterStatistics[];
    radio_stats: RadioStatistics;
}

export interface Total {
    Power: ValueObject;
    YieldDay: ValueObject;
    YieldTotal: ValueObject;
}

export interface Hints {
    time_sync: boolean;
    default_password: boolean;
    radio_problem: boolean;
    pin_mapping_issue: boolean;
}

export interface SolarCharger {
    enabled: boolean;
    power?: ValueObject;
    yieldDay?: ValueObject;
    yieldTotal?: ValueObject;
    isDataValid?: boolean;
}

export interface GridCharger {
    enabled: boolean;
    Power: ValueObject;
    isDataValid?: boolean;
}

export interface Battery {
    enabled: boolean;
    soc?: ValueObject;
    voltage?: ValueObject;
    power?: ValueObject;
    current?: ValueObject;
    isDataValid?: boolean;
    calibrating?: boolean;
    chargeToday?: ValueObject;
    dischargeToday?: ValueObject;
}

export interface PowerMeter {
    enabled: boolean;
    Power: ValueObject;
    PowerL1?: ValueObject;
    PowerL2?: ValueObject;
    PowerL3?: ValueObject;
    Import?: ValueObject;
    Export?: ValueObject;
    Consumption?: ValueObject;
    isDataValid?: boolean;
}

export interface LiveData {
    inverters: Inverter[];
    total: Total;
    hints: Hints;
    solarcharger: SolarCharger;
    gridcharger: GridCharger;
    battery: Battery;
    power_meter: PowerMeter;
}
