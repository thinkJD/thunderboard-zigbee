import * as exposes from 'zigbee-herdsman-converters/lib/exposes';
import * as m from 'zigbee-herdsman-converters/lib/modernExtend';

const e = exposes.presets;
const ea = exposes.access;

const analogInputs = {
    2: {name: 'voc', unit: 'ppb', description: 'Total volatile organic compounds (CCS811)', precision: 0, change: 5},
    3: {name: 'uv_index', unit: undefined, description: 'UV index (Si1133)', precision: 1, change: 0.1},
    4: {name: 'sound_level', unit: 'dB', description: 'Approximate sound pressure level', precision: 0, change: 2},
};

const analogInputsExtend = {
    isModernExtend: true,
    exposes: Object.values(analogInputs).map((input) => {
        const expose = e.numeric(input.name, ea.STATE).withDescription(input.description);
        return input.unit ? expose.withUnit(input.unit) : expose;
    }),
    fromZigbee: [
        {
            cluster: 'genAnalogInput',
            type: ['attributeReport', 'readResponse'],
            convert: (model, msg) => {
                const input = analogInputs[msg.endpoint.ID];
                const value = msg.data.presentValue;
                if (!input || value === undefined) return;
                const factor = 10 ** input.precision;
                return {[input.name]: Math.round(value * factor) / factor};
            },
        },
    ],
    toZigbee: [],
    configure: [
        async (device, coordinatorEndpoint) => {
            for (const [endpointId, input] of Object.entries(analogInputs)) {
                const endpoint = device.getEndpoint(Number(endpointId));
                await endpoint.bind('genAnalogInput', coordinatorEndpoint);
                await endpoint.configureReporting('genAnalogInput', [
                    {attribute: 'presentValue', minimumReportInterval: 10, maximumReportInterval: 300, reportableChange: input.change},
                ]);
            }
        },
    ],
};

export default {
    zigbeeModel: ['thunderboard-sense-zb'],
    model: 'thunderboard-sense-zb',
    vendor: 'thinkJD',
    description: 'Silicon Labs Thunderboard Sense with custom Zigbee firmware',
    extend: [
        m.temperature(),
        m.humidity(),
        m.pressure(),
        m.illuminance(),
        m.co2(),
        m.occupancy(),
        analogInputsExtend,
    ],
};
