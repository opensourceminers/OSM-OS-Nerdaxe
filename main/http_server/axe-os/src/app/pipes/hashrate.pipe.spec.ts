import { HashUnitPipe, HashValuePipe, hashScale } from './hashrate.pipe';

describe('hashrate pipes', () => {
  const value = new HashValuePipe();
  const unit = new HashUnitPipe();

  it('keeps GH/s below 1000', () => {
    expect(value.transform(620.53)).toBe(620.53);
    expect(unit.transform(620.53)).toBe('GH/s');
    expect(unit.transform(0)).toBe('GH/s');
  });

  it('switches to TH/s and PH/s', () => {
    expect(value.transform(5620)).toBeCloseTo(5.62);
    expect(unit.transform(5620)).toBe('TH/s');
    expect(unit.transform(2.5e6)).toBe('PH/s');
  });

  it('keeps the spelling of the translation', () => {
    expect(unit.transform(5620, 'Gh/s')).toBe('Th/s');
  });

  it('takes the scale of a reference value', () => {
    // a 900 GH/s pool part of a 5.6 TH/s total
    expect(value.transform(900, 5600)).toBeCloseTo(0.9);
    expect(hashScale(900, 5600).prefix).toBe('T');
  });

  it('treats a missing value as 0 GH/s', () => {
    expect(value.transform(undefined)).toBe(0);
    expect(unit.transform(NaN)).toBe('GH/s');
  });
});
