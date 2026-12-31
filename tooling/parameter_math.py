"""Reference arithmetic for opt-in integer control mappings. See docs/parameter-math.md."""
from decimal import Decimal, ROUND_HALF_UP
import math

from .definitions import validate_parameter
from .formats import require

MAX_WORD = (1 << 31) - 1
TABLE_ENTRIES = 256  # at most 1 KiB of signed words per mapping
CURVE_BUDGET = 1 / 256


def position(word):
    require(type(word) is int and -(1 << 31) <= word <= MAX_WORD, 'Expected a signed control word')
    return max(0, word)


def choice(word, count):
    """The device buckets the top 15 bits, including for a non-power-of-two count."""
    return (position(word) >> 16) * count >> 15 if 2 <= count <= 256 else 0


def interpolate(word, table):
    """Independent integer oracle for NormalizedValue::fromTable."""
    require(2 <= len(table) <= TABLE_ENTRIES, 'Expected 2..256 samples')
    index, fraction = divmod(position(word) * (len(table) - 1), MAX_WORD)
    if fraction == 0:
        return table[index]
    delta = table[index + 1] - table[index]
    amount = (abs(delta) * fraction + MAX_WORD // 2) // MAX_WORD
    return table[index] + (amount if delta >= 0 else -amount)


def curve_samples(mapping):
    """Bound the interpolation error before rounding the uniformly spaced samples.

    Each supported curve has a monotone derivative. Its maximum distance from
    a secant is where that derivative equals the slope, including on the first
    segment of a fractional power with infinite slope at zero.
    """
    high = mapping['maximum']
    low = mapping.get('minimum', 0)
    if low == high:
        return [low, high]
    if mapping['kind'] == 'power':
        exponent = mapping['exponent']

        def evaluate(x):
            return high * x ** exponent

        def stationary(slope):
            return (slope / (high * exponent)) ** (1 / (exponent - 1))
    else:
        log_ratio = math.log(high / low)

        def evaluate(x):
            return low * math.exp(log_ratio * x)

        def stationary(slope):
            return math.log(slope / (low * log_ratio)) / log_ratio

    intervals = TABLE_ENTRIES - 1
    samples = [low, *(evaluate(i / intervals) for i in range(1, intervals)), high]
    for i, (start, end) in enumerate(zip(samples, samples[1:])):
        # Both the curve and its chord are inside the segment's output range.
        if end - start <= (high - low) * CURVE_BUDGET:
            continue
        slope = (end - start) * intervals
        x = max(i / intervals, min((i + 1) / intervals, stationary(slope)))
        error = abs(evaluate(x) - (start + slope * (x - i / intervals)))
        require(error <= (high - low) * CURVE_BUDGET,
                'Curve exceeds interpolation error budget. Keep the original evaluator.')
    return samples


def integer_table(mapping, scale=1):
    """Return explicit scaled samples. Reject overflow and unsupported approximations."""
    require(type(scale) is int and 1 <= scale <= 10**9, 'Invalid units per physical unit')
    validate_parameter(dict(id='mapped', label='Mapped', default=0, display='percent', mapping=mapping))
    kind = mapping['kind']
    if kind == 'linear':
        values = [mapping['minimum'], mapping['maximum']]
    elif kind == 'anchors':
        values = mapping['values']
    else:
        values = curve_samples(mapping)
    table = tuple(int((Decimal(str(value)) * scale).to_integral_value(rounding=ROUND_HALF_UP)) for value in values)
    require(all(-(1 << 31) <= value <= MAX_WORD for value in table), 'Mapped value does not fit i32')
    require(all(a <= b for a, b in zip(table, table[1:])), 'Mapping must be nondecreasing')
    return table
