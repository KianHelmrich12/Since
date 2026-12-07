import { displayTemperature, formatCelsius } from './status-page';

describe('status page temperature', () => {
  it('formats °C the German way', () => {
    expect(formatCelsius(21.25)).toBe('21,25\u00a0°C');
    expect(formatCelsius(20)).toBe('20\u00a0°C');
    expect(formatCelsius(-5.5)).toBe('−5,5\u00a0°C');
  });

  it('tells whether the display draws at this temperature', () => {
    expect(displayTemperature(undefined)).toBeNull();
    expect(displayTemperature(null)).toBeNull();
    expect(displayTemperature(-0.25)).toBe('cold');
    expect(displayTemperature(0)).toBe('ok');
    expect(displayTemperature(50)).toBe('ok');
    expect(displayTemperature(50.25)).toBe('hot');
  });
});
