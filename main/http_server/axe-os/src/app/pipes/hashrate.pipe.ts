import { Pipe, PipeTransform } from '@angular/core';

/**
 * Auto scaling for hashrates the API reports in GH/s: GH/s below 1000,
 * TH/s from 1000 GH/s, PH/s from 1 000 000 GH/s. `ref` picks the scale
 * from another value, so related figures (a total and its per-pool parts)
 * share one unit.
 */
export function hashScale(ghs: number, ref?: number): { div: number; prefix: string } {
  const v = Math.abs(Number(ref ?? ghs));
  if (!Number.isFinite(v) || v < 1e3) return { div: 1, prefix: 'G' };
  if (v < 1e6) return { div: 1e3, prefix: 'T' };
  return { div: 1e6, prefix: 'P' };
}

/** A GH/s value in the unit of `hashUnit` (format it with the number pipe). */
@Pipe({ name: 'hashValue' })
export class HashValuePipe implements PipeTransform {
  transform(ghs: number | null | undefined, ref?: number | null): number {
    const n = Number(ghs);
    if (!Number.isFinite(n)) return 0;
    return n / hashScale(n, ref ?? undefined).div;
  }
}

/**
 * The unit for a GH/s value: `ghUnit` (the translated "GH/s" or "Gh/s")
 * with its G swapped for the scale's prefix.
 */
@Pipe({ name: 'hashUnit' })
export class HashUnitPipe implements PipeTransform {
  transform(ghs: number | null | undefined, ghUnit: string = 'GH/s', ref?: number | null): string {
    const { prefix } = hashScale(Number(ghs), ref ?? undefined);
    return ghUnit.replace(/^G/, prefix);
  }
}
